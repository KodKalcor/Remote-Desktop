/* Build a regular, deterministic ZIP on a worker thread. The peer receives a
 * single file offer, never a request to create paths or unpack an archive. */
#ifndef UNICODE
#define UNICODE
#endif
#include "rd_session.h"
#include <shlobj.h>
#include <process.h>
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>

#define ENTRY_CAP 4096u
#define BLOCK_BYTES 65536
typedef struct item {
    uint32_t offset,crc,len;
    uint16_t name_len,time,date;
    int dir;
    char *name;
} item;
typedef struct rd_folder {
    HANDLE task,archive;
    wchar_t source[MAX_PATH],name[MAX_PATH];
    volatile LONG cancel;
    item *items;
    unsigned count;
    uint32_t at,table[256];
    uint8_t bytes[BLOCK_BYTES];
} rd_folder;

static int write_bytes(rd_folder *j,const void *p,DWORD n){
    DWORD written=0;
    if(n>=UINT32_MAX-j->at||InterlockedCompareExchange(&j->cancel,0,0)||
       !WriteFile(j->archive,p,n,&written,NULL)||written!=n)return 0;
    j->at+=n;
    return 1;
}
static void le16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static void le32(uint8_t *p,uint32_t v){le16(p,(uint16_t)v);le16(p+2,(uint16_t)(v>>16));}
static int add_record(rd_folder *j,item *entry,int central){
    uint8_t data[46]={0},*p=data;
    le32(p,central?0x02014b50u:0x04034b50u);
    if(central){
        le16(p+4,20);le32(p+38,entry->dir?16:0);le32(p+42,entry->offset);p+=2;
    }
    le16(p+4,20);le16(p+6,entry->dir?0x0800:0x0808);
    le16(p+10,entry->time);le16(p+12,entry->date);
    if(central){
        le32(p+14,entry->crc);le32(p+18,entry->len);le32(p+22,entry->len);
    }
    le16(p+26,entry->name_len);
    return write_bytes(j,data,central?46:30)&&write_bytes(j,entry->name,entry->name_len);
}
static int add_item(rd_folder *j,HANDLE file,const wchar_t *relative,BY_HANDLE_FILE_INFORMATION *info,int dir){
    if(j->count>=ENTRY_CAP||(!dir&&(info->nFileSizeHigh||info->nFileSizeLow==UINT32_MAX)))return 0;
    item *entry=j->items+j->count++;
    entry->offset=j->at;entry->dir=dir;
    entry->name=malloc(MAX_PATH*4+2);
    if(!entry->name)return 0;
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,relative,-1,entry->name,MAX_PATH*4,NULL,NULL);
    if(n<2)return 0;
    n--;
    for(int i=0;i<n;i++)if(entry->name[i]=='\\')entry->name[i]='/';
    if(dir)entry->name[n++]='/';
    entry->name_len=(uint16_t)n;
    FILETIME local;
    if(!FileTimeToLocalFileTime(&info->ftLastWriteTime,&local)||
       !FileTimeToDosDateTime(&local,&entry->date,&entry->time))entry->date=33;
    if(!add_record(j,entry,0))return 0;
    if(dir)return 1;
    uint32_t crc=0xffffffff;
    entry->len=info->nFileSizeLow;
    for(uint32_t left=entry->len;left;){
        DWORD block=min(left,BLOCK_BYTES),nread;
        if(!ReadFile(file,j->bytes,block,&nread,NULL)||nread!=block||!write_bytes(j,j->bytes,block))return 0;
        for(DWORD i=0;i<block;i++)crc=(crc>>8)^j->table[(crc^j->bytes[i])&255];
        left-=block;
    }
    entry->crc=~crc;
    uint8_t footer[16]={0x50,0x4b,7,8};
    le32(footer+4,entry->crc);le32(footer+8,entry->len);le32(footer+12,entry->len);
    return write_bytes(j,footer,sizeof(footer));
}
static int collect(rd_folder *j,const wchar_t *path,unsigned prefix,unsigned depth){
    size_t len=wcslen(path);
    if(len>=MAX_PATH-3||depth>32||InterlockedCompareExchange(&j->cancel,0,0))return 0;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if(h==INVALID_HANDLE_VALUE)return 0;
    BY_HANDLE_FILE_INFORMATION info;
    int ok=GetFileType(h)==FILE_TYPE_DISK&&GetFileInformationByHandle(h,&info)&&
        !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM));
    int dir=ok&&!!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY);
    if(ok)ok=add_item(j,h,path+prefix,&info,dir);
    if(ok&&dir){
        wchar_t child[MAX_PATH];
        swprintf(child,MAX_PATH,L"%ls\\*",path);
        WIN32_FIND_DATAW f;
        HANDLE scan=FindFirstFileW(child,&f);
        if(scan==INVALID_HANDLE_VALUE)ok=GetLastError()==ERROR_FILE_NOT_FOUND;
        else{
            do {
                if(!wcscmp(f.cFileName,L".")||!wcscmp(f.cFileName,L".."))continue;
                if(len+wcslen(f.cFileName)+2>MAX_PATH||wcspbrk(f.cFileName,L":/\\")){ok=0;break;}
                swprintf(child,MAX_PATH,L"%ls\\%ls",path,f.cFileName);
                if(!collect(j,child,prefix,depth+1)){ok=0;break;}
            }while(FindNextFileW(scan,&f));
            if(GetLastError()!=ERROR_NO_MORE_FILES)ok=0;
            FindClose(scan);
        }
    }
    CloseHandle(h);
    return ok;
}
static unsigned __stdcall build_archive(void *arg){
    rd_folder *j=arg;
    for(unsigned i=0;i<256;i++){
        uint32_t crc=i;
        for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^(crc&1?0xedb88320u:0);
        j->table[i]=crc;
    }
    j->items=calloc(ENTRY_CAP,sizeof(item));
    if(!j->items)return 1;
    wchar_t dir[MAX_PATH],tmp[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir);
    if(!n||n>MAX_PATH-16||!GetTempFileNameW(dir,L"rdf",0,tmp))return 1;
    j->archive=CreateFileW(tmp,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(j->archive==INVALID_HANDLE_VALUE){j->archive=NULL;DeleteFileW(tmp);return 1;}
    unsigned prefix=(unsigned)(wcsrchr(j->source,L'\\')+1-j->source);
    if(!collect(j,j->source,prefix,0))return 1;
    uint32_t pos=j->at;
    for(unsigned i=0;i<j->count;i++)if(!add_record(j,j->items+i,1))return 1;
    uint8_t end[22]={0x50,0x4b,5,6};
    le16(end+8,(uint16_t)j->count);le16(end+10,(uint16_t)j->count);
    le32(end+12,j->at-pos);le32(end+16,pos);
    LARGE_INTEGER start={0};
    return !write_bytes(j,end,sizeof(end))||!SetFilePointerEx(j->archive,start,NULL,FILE_BEGIN);
}
void rd_folder_cancel(struct rd_folder **job){
    rd_folder *j=*job;
    if(!j)return;
    InterlockedExchange(&j->cancel,1);
    if(j->task){
        CancelSynchronousIo(j->task);
        WaitForSingleObject(j->task,INFINITE);
        CloseHandle(j->task);
    }
    if(j->archive)CloseHandle(j->archive);
    for(unsigned i=0;i<j->count;i++)free(j->items[i].name);
    free(j->items);
    SecureZeroMemory(j,sizeof(*j));free(j);*job=NULL;
}
int rd_folder_ready(struct rd_folder **job,HANDLE *file,wchar_t name[MAX_PATH]){
    rd_folder *j=*job;DWORD result=1;
    if(!j||WaitForSingleObject(j->task,0)!=WAIT_OBJECT_0)return 0;
    GetExitCodeThread(j->task,&result);
    if(!result){*file=j->archive;j->archive=NULL;wcscpy(name,j->name);}
    rd_folder_cancel(job);
    return result?-1:1;
}
static int enqueue_folder(rd_transfer *t,const wchar_t *path){
    const wchar_t *name=wcsrchr(path,L'\\');
    if(!name||!name[1]||path[1]!=L':'||wcslen(path)>=MAX_PATH-5||wcschr(path+2,L':'))return 0;
    rd_folder *j=calloc(1,sizeof(*j));
    if(!j)return 0;
    wcscpy(j->source,path);
    swprintf(j->name,MAX_PATH,L"%ls.zip",name+1);
    t->folder=j;
    j->task=(HANDLE)_beginthreadex(NULL,0,build_archive,j,0,NULL);
    if(!j->task){rd_folder_cancel(&t->folder);return 0;}
    return 1;
}
int rd_folder_offer(rd_transfer *t,HWND owner,rd_report report,const wchar_t *path){
    if(t->file||t->folder){report(L"Дождитесь окончания передачи.");return 0;}
    wchar_t chosen[MAX_PATH]={0};
    if(!path){
        HRESULT hr=OleInitialize(NULL);
        BROWSEINFOW choose={.hwndOwner=owner,.lpszTitle=L"Выберите папку для отправки в ZIP",
                           .ulFlags=BIF_RETURNONLYFSDIRS|BIF_USENEWUI};
        PIDLIST_ABSOLUTE folder=SHBrowseForFolderW(&choose);
        if(folder){SHGetPathFromIDListW(folder,chosen);CoTaskMemFree(folder);}
        if(SUCCEEDED(hr))OleUninitialize();
        if(!*chosen)return 0;
        path=chosen;
    }
    wchar_t note[640];
    swprintf(note,640,L"Передать папку целиком, включая вложенные и скрытые файлы?\n\n%ls\n\nПолучатель сохранит ZIP. Максимум 4096 элементов и 4 ГБ. Ссылки и системные файлы не поддерживаются.",path);
    if(MessageBoxW(owner,note,L"Отправить папку",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return 0;
    if(!enqueue_folder(t,path)){report(L"Не удалось подготовить папку.");return 0;}
    report(L"Подготовка ZIP…");
    return 0;
}
