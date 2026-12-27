#include "rd_session.h"
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define BLOCK (256u * 1024u)
enum file_state { REFUSED, NEXT, COMPLETE, CANCEL };

void rd_file_close(rd_transfer *t) {
    if (t->file) {
        if (t->receiving) {
            FILE_DISPOSITION_INFO remove={.DeleteFile=TRUE};
            SetFileInformationByHandle(t->file,FileDispositionInfo,&remove,sizeof(remove));
        }
        CloseHandle(t->file);
    }
    *t=(rd_transfer){0};
}

static int respond(rd_connection *c,uint8_t state) {
    return rd_connection_send(c,RD_MSG_FILE_STATE,&state,1);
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
    if (t->file) { report(L"Дождитесь окончания передачи."); return 0; }
    wchar_t path[MAX_PATH]={0};
    OPENFILENAMEW dialog={.lStructSize=sizeof(dialog),.hwndOwner=owner,
        .lpstrTitle=printing?L"Отправить PDF на печать участнику":L"Отправить файл",
        .lpstrFilter=printing?pdf_filter:NULL,.lpstrFile=path,.nMaxFile=MAX_PATH,
        .Flags=OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST};
    if(selected){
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
    unsigned char packet[8+4*MAX_PATH];
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path+dialog.nFileOffset,-1,
                              (char *)packet+8,sizeof(packet)-8,NULL,NULL);
    if (h==INVALID_HANDLE_VALUE || n<=1 || GetFileType(h)!=FILE_TYPE_DISK ||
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
    t->file=h;
    t->printing=printing;
    t->size=(uint64_t)size.QuadPart;
    for (int i=0;i<8;i++) packet[i]=(uint8_t)(t->size>>(56-8*i));
    report(L"Ожидание согласия на приём файла…");
    int rc=rd_connection_send(peer,printing?RD_MSG_PRINT_JOB:RD_MSG_FILE_TRANSFER,packet,8+n-1);
    if(rc)rd_file_close(t);
    return rc;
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
static int prepare(rd_transfer *t,HWND owner,const uint8_t *p,uint32_t n,int printing) {
    uint64_t size;
    wchar_t path[MAX_PATH]={0};
    if(rd_file_metadata(p,n,path,&size))return -1;
    wchar_t title[140];
    if(printing && (!pdf_name(path)||size<5))return -1;
    swprintf(title,140,printing?L"Сохранить PDF для печати (%llu байт)":L"Принять файл (%llu байт) под новым именем", (unsigned long long)size);
    OPENFILENAMEW dlg={.lStructSize=sizeof(dlg),.hwndOwner=owner,.lpstrTitle=title,.lpstrFile=path,
        .lpstrFilter=printing?pdf_filter:NULL,.lpstrDefExt=printing?L"pdf":NULL,
        .nMaxFile=MAX_PATH,.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST};
    if (!GetSaveFileNameW(&dlg)) return 0;
    if(printing && (!pdf_name(path)||path[1]!=L':'||GetDriveTypeW((wchar_t[]){path[0],L':',L'\\',0})!=DRIVE_FIXED))return -1;
    if (wcslen(path)+8>=MAX_PATH || GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES) return -1;
    wcscpy(t->path,path);
    swprintf(t->partial,MAX_PATH,L"%ls.rdpart",path);
    HANDLE h=CreateFileW(t->partial,GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (h==INVALID_HANDLE_VALUE) return -1;
    t->file=h;
    t->receiving=1;
    t->printing=printing;
    t->size=size;
    return 1;
}

int rd_file_message(rd_transfer *t,HWND owner,rd_connection *peer,rd_message_type type,
                    const void *payload,uint32_t bytes,rd_report report) {
    const uint8_t *p=payload;
    if (type==RD_MSG_FILE_TRANSFER || type==RD_MSG_PRINT_JOB) {
        if (t->file) return respond(peer,REFUSED);
        int rc=prepare(t,owner,p,bytes,type==RD_MSG_PRINT_JOB);
        if (rc<=0) {
            report(rc ? L"Нельзя сохранить файл. Выберите новое имя." : L"Приём отклонён.");
            return respond(peer,REFUSED);
        }
    } else if (type==RD_MSG_FILE_DATA) {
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
        t->offset+=bytes;
    } else {
        if (type!=RD_MSG_FILE_STATE || bytes!=1 || *p>CANCEL) return -1;
        if (*p==REFUSED || *p==CANCEL || *p==COMPLETE) {
            if (*p==COMPLETE && (!t->file || t->receiving || t->offset!=t->size)) return -1;
            report(*p==COMPLETE ? L"Файл доставлен." : L"Передача отменена.");
            rd_file_close(t);
            return 0;
        }
        if (!t->file || t->receiving || t->offset>=t->size) return -1;
        DWORD n=(DWORD)min(t->size-t->offset,BLOCK),read=0;
        uint8_t *block=malloc(n);
        if (!block || !ReadFile(t->file,block,n,&read,NULL) || read!=n) {
            free(block);
            rd_file_close(t);
            report(L"Ошибка чтения файла.");
            return respond(peer,CANCEL);
        }
        int rc=rd_connection_send(peer,RD_MSG_FILE_DATA,block,n);
        free(block);
        t->offset+=n;
        progress(t,report);
        return rc;
    }
    if (t->offset==t->size) {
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
