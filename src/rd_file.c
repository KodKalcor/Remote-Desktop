#include "rd_session.h"
#include "rd_local.h"
#include <shlobj.h>
#include <commdlg.h>
#include <mbedtls/sha256.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define BLOCK (256u * 1024u)
enum file_state { REFUSED, NEXT, COMPLETE, CANCEL, OFFSET, PREFIX, DIGEST };
typedef struct rd_resume {
    mbedtls_sha256_context hash;
    uint64_t skip;
    int hashing,waiting,has_prefix,done,retained;
    uint8_t prefix[32];
} rd_resume;

void rd_file_close(rd_transfer *t) {
    rd_folder_cancel(&t->folder);
    if (t->file) {
        if (t->receiving&&(!t->resume||(!t->offset&&!t->resume->retained))) {
            FILE_DISPOSITION_INFO remove={.DeleteFile=TRUE};
            SetFileInformationByHandle(t->file,FileDispositionInfo,&remove,sizeof(remove));
        }
        CloseHandle(t->file);
    }
    if(t->resume){
        mbedtls_sha256_free(&t->resume->hash);
        free(t->resume);
    }
    *t=(rd_transfer){0};
}

static int respond(rd_connection *c,uint8_t state) {
    return rd_connection_send(c,RD_MSG_FILE_STATE,&state,1);
}

static void count_bytes(uint8_t *p,uint64_t n){
    for(int i=0;i<8;i++)p[i]=(uint8_t)(n>>(56-i*8));
}
static uint64_t read_count(const uint8_t *p){
    uint64_t n=0;
    for(int i=0;i<8;i++)n=n*256+p[i];
    return n;
}
static int resume_init(rd_transfer *t){
    t->resume=calloc(1,sizeof(*t->resume));
    if(!t->resume)return -1;
    mbedtls_sha256_init(&t->resume->hash);
    return mbedtls_sha256_starts(&t->resume->hash,0);
}
static int digest_now(rd_resume *r,uint8_t out[32]){
    mbedtls_sha256_context copy;
    mbedtls_sha256_init(&copy);
    mbedtls_sha256_clone(&copy,&r->hash);
    int rc=mbedtls_sha256_finish(&copy,out);
    mbedtls_sha256_free(&copy);
    return rc;
}
static int send_digest(rd_transfer *t,rd_connection *peer,int prefix){
    uint8_t state[33]={prefix?PREFIX:DIGEST};
    if(digest_now(t->resume,state+1))return -1;
    if(!prefix)t->resume->done=1;
    return rd_connection_send(peer,RD_MSG_FILE_STATE,state,sizeof(state));
}
static int checked_prefix(rd_transfer *t,rd_connection *peer,rd_report report){
    uint8_t actual[32];
    if(digest_now(t->resume,actual)||memcmp(actual,t->resume->prefix,32)){
        report(L"Содержимое файла изменилось. Сохраните заново под другим именем.");
        rd_file_close(t);return respond(peer,CANCEL);
    }
    t->resume->waiting=0;
    report(L"Часть файла проверена. Передача продолжается.");
    return respond(peer,NEXT);
}
static int start_offer(rd_transfer *t,rd_connection *peer,rd_report report,HANDLE file,
                       const wchar_t *name,uint64_t size,int printing){
    uint8_t packet[8+4*MAX_PATH];
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name,-1,(char *)packet+8,sizeof(packet)-8,NULL,NULL);
    if(n<=1){CloseHandle(file);report(L"Проверьте имя файла.");return 0;}
    t->file=file;t->printing=printing;t->size=size;
    if(!printing&&rd_resume_peer(peer)&&resume_init(t)){rd_file_close(t);return -1;}
    count_bytes(packet,size);
    report(L"Ожидание согласия на приём файла…");
    int rc=rd_connection_send(peer,printing?RD_MSG_PRINT_JOB:RD_MSG_FILE_TRANSFER,packet,8+n-1);
    if(rc)rd_file_close(t);
    return rc;
}
void rd_file_tick(rd_transfer *t,rd_connection *peer,rd_report report){
    if(t->folder){
        wchar_t name[MAX_PATH];HANDLE archive=NULL;
        int ready=rd_folder_ready(&t->folder,&archive,name);
        if(!ready)return;
        LARGE_INTEGER size;
        if(ready<0||!GetFileSizeEx(archive,&size)){
            if(archive)CloseHandle(archive);
            report(L"Папка не отправлена. Проверьте размер, права и ссылки.");return;
        }
        start_offer(t,peer,report,archive,name,(uint64_t)size.QuadPart,0);
        return;
    }
    rd_resume *r=t->resume;
    if(!r||!r->hashing)return;
    /* Hash on both sides in short slices. Only the sender discloses a digest.
       The receiver never sends local file contents, names or prefix hashes. */
    uint8_t chunk[65536];
    ULONGLONG until=GetTickCount64()+4;
    do{
        DWORD n=(DWORD)min(sizeof(chunk),r->skip-t->offset),got=0;
        if(!ReadFile(t->file,chunk,n,&got,NULL)||got!=n||mbedtls_sha256_update(&r->hash,chunk,n)){
            rd_file_close(t);respond(peer,CANCEL);report(L"Не удалось проверить сохранённую часть.");return;
        }
        t->offset+=n;
    }while(t->offset<r->skip&&GetTickCount64()<until);
    if(t->offset!=r->skip)return;
    r->hashing=0;
    if(!t->receiving)send_digest(t,peer,1);
    else if(r->has_prefix)checked_prefix(t,peer,report);
}

static void progress(rd_transfer *t,rd_report report) {
    wchar_t text[96];
    swprintf(text,96,L"%ls файла · %.1f%%",t->receiving ? L"Приём" : L"Отправка",
             t->size?100.0*t->offset/t->size:100.);
    report(text);
}

static const wchar_t pdf_filter[]=L"PDF (*.pdf)\0*.pdf\0";
static int pdf_name(const wchar_t *path) {
    size_t n=wcslen(path);
    return n>4 && !_wcsicmp(path+n-4,L".pdf") && !wcschr(path+2,L':');
}
static int offer(rd_transfer *t, HWND owner,rd_connection *peer,rd_report report,int printing,const wchar_t *selected) {
    if (t->file||t->folder) { report(L"Дождитесь окончания передачи."); return 0; }
    wchar_t path[MAX_PATH]={0};
    OPENFILENAMEW dialog={.lStructSize=sizeof(dialog),.hwndOwner=owner,
        .lpstrTitle=printing?L"Отправить PDF на печать участнику":L"Отправить файл",
        .lpstrFilter=printing?pdf_filter:NULL,.lpstrFile=path,.nMaxFile=MAX_PATH,
        .Flags=OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST};
    if(selected){
        DWORD attr=GetFileAttributesW(selected);
        if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY)&&!(attr&FILE_ATTRIBUTE_REPARSE_POINT))
            return rd_folder_offer(t,owner,report,selected);
        const wchar_t *leaf=wcsrchr(selected,L'\\');
        if(!leaf||!leaf[1]||wcslen(selected)>=MAX_PATH)return -1;
        wcscpy(path,selected);
        dialog.nFileOffset=(WORD)(leaf-selected+1);
    }else if (!GetOpenFileNameW(&dialog)) return 0;
    if(printing && !pdf_name(path)){report(L"Выберите PDF, сохранённый виртуальным принтером.");return 0;}
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        selected?FILE_FLAG_OPEN_REPARSE_POINT:0,NULL);
    if(selected&&h!=INVALID_HANDLE_VALUE){
        BY_HANDLE_FILE_INFORMATION info;
        if(!GetFileInformationByHandle(h,&info)||
           info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)){
            CloseHandle(h);h=INVALID_HANDLE_VALUE;
        }
    }
    LARGE_INTEGER size;
    if (h==INVALID_HANDLE_VALUE || GetFileType(h)!=FILE_TYPE_DISK ||
        !GetFileSizeEx(h,&size) || size.QuadPart<0) {
        if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
        report(L"Не удалось открыть файл для чтения.");
        return 0;
    }
    if(printing) {
        char magic[5];DWORD got;
        if(!ReadFile(h,magic,5,&got,NULL)||got!=5||memcmp(magic,"%PDF-",5)||
           SetFilePointer(h,0,NULL,FILE_BEGIN)==INVALID_SET_FILE_POINTER) {
            CloseHandle(h);report(L"Файл не является PDF.");return 0;
        }
    }
    return start_offer(t,peer,report,h,path+dialog.nFileOffset,(uint64_t)size.QuadPart,printing);
}
int rd_file_offer(rd_transfer *t,HWND owner,rd_connection *peer,rd_report report) {
    return offer(t,owner,peer,report,0,NULL);
}
int rd_file_offer_selected(rd_transfer *t,HWND owner,rd_connection *peer,rd_report report,const wchar_t *path) {
    return offer(t,owner,peer,report,0,path);
}
int rd_print_offer(rd_transfer *t,HWND owner,rd_connection *peer,rd_report report) {
    return offer(t,owner,peer,report,1,NULL);
}

/* Only the receiver can choose the destination. Commit a complete transfer
 * through its original file handle, without replacing an existing file. */
static int complete(rd_transfer *t) {
    DWORD bytes=(DWORD)(wcslen(t->path)*sizeof(wchar_t));
    DWORD n=sizeof(FILE_RENAME_INFO)+bytes;
    FILE_RENAME_INFO *info=calloc(1,n);
    if (!info) { rd_file_close(t); return -1; }
    info->FileNameLength=bytes;
    memcpy(info->FileName,t->path,bytes);
    int ok=FlushFileBuffers(t->file) && SetFileInformationByHandle(t->file,FileRenameInfo,info,n);
    free(info);
    if (ok) t->receiving=0;
    rd_file_close(t);
    return ok ? 0 : -1;
}

int rd_file_metadata(const uint8_t *p,uint32_t n,wchar_t name[MAX_PATH],uint64_t *size) {
    if (!p || n<9 || n>8+4*MAX_PATH || (p[0]&128) || memchr(p+8,0,n-8)) return -1;
    int len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(const char*)p+8,n-8,name,MAX_PATH-1);
    if(len<=0)return -1;
    name[len]=0;
    if(name[0]=='.'||wcspbrk(name,L"<>:\"/\\|?*"))return -1;
    for(int i=0;i<len;i++)
        if(name[i]<32||(name[i]>=0x202a&&name[i]<=0x202e)||(name[i]>=0x2066&&name[i]<=0x2069))return -1;
    *size=0;
    for(int i=0;i<8;i++)*size=(*size<<8)|p[i];
    return 0;
}
static int open_partial(rd_transfer *t,int resume,int existing){
    HANDLE h=CreateFileW(t->partial,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,
        existing?OPEN_EXISTING:CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return -1;
    BY_HANDLE_FILE_INFORMATION info;
    LARGE_INTEGER size;
    if(GetFileType(h)!=FILE_TYPE_DISK||!GetFileInformationByHandle(h,&info)||
       info.nNumberOfLinks!=1||(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||
       !GetFileSizeEx(h,&size)||size.QuadPart<0||(uint64_t)size.QuadPart>t->size||(!resume&&existing)){
        CloseHandle(h);return -1;
    }
    t->file=h;t->receiving=1;
    if(resume){
        if(resume_init(t)){t->receiving=!existing;rd_file_close(t);return -1;}
        rd_resume *r=t->resume;
        r->retained=existing;
        if(size.QuadPart){
            r->skip=(uint64_t)size.QuadPart;r->hashing=r->waiting=1;
        }
    }
    return 1;
}
static int prepare(rd_transfer *t,HWND owner,const uint8_t *p,uint32_t n,int printing,int resume) {
    uint64_t size;
    wchar_t path[MAX_PATH]={0};
    if(rd_file_metadata(p,n,path,&size))return -1;
    wchar_t title[140];
    if(printing && (!pdf_name(path)||size<5))return -1;
    swprintf(title,140,printing?L"Сохранить PDF для печати (%llu байт)":L"Принять файл (%llu байт) под новым именем", (unsigned long long)size);
    OPENFILENAMEW dlg={.lStructSize=sizeof(dlg),.hwndOwner=owner,.lpstrTitle=title,.lpstrFile=path,
        .lpstrFilter=printing?pdf_filter:NULL,.lpstrDefExt=printing?L"pdf":NULL,
        .nMaxFile=MAX_PATH,.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST};
    PWSTR downloads=NULL;
    if(rd_desktop_flag(L"downloads",0)&&
       SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads,0,NULL,&downloads)))
        dlg.lpstrInitialDir=downloads;
    BOOL chosen=GetSaveFileNameW(&dlg);
    CoTaskMemFree(downloads);
    if(!chosen)return 0;
    if(printing && (!pdf_name(path)||path[1]!=L':'||GetDriveTypeW((wchar_t[]){path[0],L':',L'\\',0})!=DRIVE_FIXED))return -1;
    if (wcslen(path)+8>=MAX_PATH || GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES) return -1;
    wcscpy(t->path,path);
    swprintf(t->partial,MAX_PATH,L"%ls.rdpart",path);
    t->printing=printing;t->size=size;
    int exists=GetFileAttributesW(t->partial)!=INVALID_FILE_ATTRIBUTES;
    if(exists){
        if(!resume)return -1;
        int choice=MessageBoxW(owner,L"Найдена незавершённая загрузка с этим именем. Сверить полученные ранее данные с отправителем и продолжить?\n\nЕсли файл изменился, сохраните его под другим именем.",
                               L"Продолжить загрузку",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2);
        if(choice!=IDYES)return 0;
    }
    return open_partial(t,resume,exists);
}

int rd_file_message(rd_transfer *t,HWND owner,rd_connection *peer,rd_message_type type,
                    const void *payload,uint32_t bytes,rd_report report) {
    const uint8_t *p=payload;
    if (type==RD_MSG_FILE_TRANSFER || type==RD_MSG_PRINT_JOB) {
        if(type==RD_MSG_PRINT_JOB&&!rd_desktop_flag(L"acceptPrint",1)){
            report(L"Приём заданий печати отключён в настройках.");
            return respond(peer,REFUSED);
        }
        if (t->file||t->folder) return respond(peer,REFUSED);
        int rc=prepare(t,owner,p,bytes,type==RD_MSG_PRINT_JOB,type==RD_MSG_FILE_TRANSFER&&rd_resume_peer(peer));
        if (rc<=0) {
            report(rc ? L"Нельзя сохранить файл. Выберите новое имя." : L"Приём отклонён.");
            return respond(peer,REFUSED);
        }
        if(t->resume&&t->resume->waiting){
            uint8_t state[9]={OFFSET};count_bytes(state+1,t->resume->skip);
            report(L"Сверяем сохранённую часть файла…");
            return rd_connection_send(peer,RD_MSG_FILE_STATE,state,sizeof(state));
        }
        if(t->resume)return respond(peer,NEXT);
    } else if (type==RD_MSG_FILE_DATA) {
        if(t->resume&&t->resume->waiting)return -1;
        if (!t->file || !t->receiving || !bytes || bytes>BLOCK || bytes>t->size-t->offset) return -1;
        if(t->printing&&!t->offset&&(bytes<5||memcmp(p,"%PDF-",5))) {
            rd_file_close(t);return respond(peer,CANCEL);
        }
        DWORD written=0;
        if (!WriteFile(t->file,p,bytes,&written,NULL) || written!=bytes) {
            report(L"Ошибка записи. Передача остановлена.");
            rd_file_close(t);
            return respond(peer,CANCEL);
        }
        if(t->resume&&mbedtls_sha256_update(&t->resume->hash,p,bytes))return -1;
        t->offset+=bytes;
    } else if(type==RD_MSG_FILE_STATE&&bytes>1){
        rd_resume *r=t->resume;
        if(!r||!t->file)return -1;
        if(bytes==9&&*p==OFFSET&&!t->receiving&&!t->offset&&!r->skip&&!r->done){
            uint64_t n=read_count(p+1);
            if(!n||n>t->size)return -1;
            r->hashing=1;r->skip=n;
            report(L"Сверяем начало файла…");
            return 0;
        }
        if(bytes==33&&*p==PREFIX&&t->receiving&&r->waiting&&!r->has_prefix){
            memcpy(r->prefix,p+1,32);r->has_prefix=1;
            return r->hashing?0:checked_prefix(t,peer,report);
        }
        if(bytes!=33||*p!=DIGEST||!t->receiving||r->waiting||t->offset!=t->size)return -1;
        uint8_t hash[32];
        if(digest_now(r,hash)||memcmp(hash,p+1,32)){
            report(L"Контрольная сумма не совпала. Файл не сохранён.");
            if(!r->retained)t->offset=0;
            rd_file_close(t);return respond(peer,CANCEL);
        }
        r->done=1;
    } else {
        if (type!=RD_MSG_FILE_STATE || bytes!=1 || *p>CANCEL) return -1;
        if (*p==REFUSED || *p==CANCEL || *p==COMPLETE) {
            if (*p==COMPLETE && (!t->file || t->receiving || t->offset!=t->size || (t->resume&&!t->resume->done))) return -1;
            report(*p==COMPLETE ? L"Файл доставлен." : L"Передача отменена.");
            rd_file_close(t);
            return 0;
        }
        if (!t->file || t->receiving || t->offset>t->size ||
            (t->resume&&(t->resume->hashing||t->resume->done))) return -1;
        if(t->offset==t->size)return t->resume?send_digest(t,peer,0):-1;
        DWORD n=(DWORD)min(t->size-t->offset,BLOCK),read=0;
        uint8_t *block=malloc(n);
        if (!block || !ReadFile(t->file,block,n,&read,NULL) || read!=n) {
            free(block);
            rd_file_close(t);
            report(L"Ошибка чтения файла.");
            return respond(peer,CANCEL);
        }
        if(t->resume&&mbedtls_sha256_update(&t->resume->hash,block,n)){free(block);return -1;}
        int rc=rd_connection_send(peer,RD_MSG_FILE_DATA,block,n);
        free(block);
        t->offset+=n;
        progress(t,report);
        if(!rc&&t->resume&&t->offset==t->size)return send_digest(t,peer,0);
        return rc;
    }
    if (t->offset==t->size) {
        if(t->resume&&!t->resume->done)return 0;
        int printing=t->printing;
        wchar_t saved[MAX_PATH];
        wcscpy(saved,t->path);
        int ok=complete(t)==0;
        report(ok ? L"Файл сохранён." : L"Ошибка при сохранении файла.");
        int rc=respond(peer,ok?COMPLETE:CANCEL);
        if(ok && printing && MessageBoxW(owner,
            L"Открыть полученный PDF для печати? Открывайте документы только от знакомого отправителя. В просмотрщике нажмите Ctrl+P и выберите принтер.",
            L"Печать на этом компьютере",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES) {
            if((INT_PTR)ShellExecuteW(owner,L"open",saved,NULL,NULL,SW_SHOWNORMAL)<=32)
                report(L"PDF сохранён. Откройте его в приложении для печати.");
        }
        return rc;
    }
    progress(t,report);
    return respond(peer,NEXT);
}
