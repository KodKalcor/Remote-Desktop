#include "rd_record.h"
#include "rd_local.h"
#include <vfw.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>

static int valid_directory(const wchar_t *path){
    if(!path||!*path||wcslen(path)>MAX_PATH-72||path[1]!=L':'||path[2]!=L'\\')return 0;
    DWORD flags=GetFileAttributesW(path);
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_DIRECTORY);
}
int rd_record_get_folder(wchar_t path[MAX_PATH]){
    wchar_t custom[MAX_PATH]={0};
    int result=rd_secret_load(L"record-folder.dat",custom,sizeof(custom));
    path[0]=0;
    if(result)return result;
    if(!wmemchr(custom,0,MAX_PATH)||!valid_directory(custom))return -1;
    wcscpy(path,custom);
    return 0;
}
int rd_record_save_folder(const wchar_t *path){
    if(!path||!*path)return rd_local_delete(L"record-folder.dat");
    if(!valid_directory(path))return -1;
    wchar_t custom[MAX_PATH]={0};
    wcscpy(custom,path);
    return rd_secret_save(L"record-folder.dat",custom,sizeof(custom));
}
int rd_record_folder(wchar_t path[MAX_PATH]) {
    int result=rd_record_get_folder(path);
    if(result<=0)return result;
    return rd_record_default_folder(path);
}
int rd_record_default_folder(wchar_t path[MAX_PATH]){
    if(FAILED(SHGetFolderPathW(NULL,CSIDL_MYVIDEO|CSIDL_FLAG_CREATE,NULL,0,path))||wcslen(path)>MAX_PATH-72)return -1;
    wcscat(path,L"\\Remote Desktop");
    return CreateDirectoryW(path,NULL)||GetLastError()==ERROR_ALREADY_EXISTS?0:-1;
}
rd_record *rd_auto_record(int incoming,unsigned w,unsigned h,ULONGLONG now) {
    wchar_t folder[MAX_PATH],name[MAX_PATH];
    if(rd_record_folder(folder))return NULL;
    SYSTEMTIME t;GetLocalTime(&t);
    swprintf(name,MAX_PATH,L"%ls\\%ls-%04u%02u%02u-%02u%02u%02u-%03u.avi",folder,incoming?L"Incoming":L"Outgoing",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    return rd_record_create(name,w,h,now);
}
#include <stdlib.h>
#include <string.h>

/* Keep the last received JPEG for periods without screen updates. */
struct rd_record {
    PAVIFILE file;
    PAVISTREAM stream;
    unsigned width,height;
    ULONGLONG start,bytes;
    uint8_t *jpeg;
    size_t size,capacity;
    LONG count;
    int failed;
};

int rd_record_finish(rd_record **out) {
    rd_record *r=*out;
    if(!r)return 0;
    int ok=!r->failed && r->count>0;
    if(r->stream)AVIStreamRelease(r->stream);
    if(r->file)AVIFileRelease(r->file);
    AVIFileExit();
    free(r->jpeg);
    free(r);
    *out=NULL;
    return ok?0:-1;
}

rd_record *rd_record_create(const wchar_t *path,unsigned width,unsigned height,ULONGLONG now) {
    if(!path || !width || !height || width>RD_MAX_DIM || height>RD_MAX_DIM ||
       GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES)return NULL;
    rd_record *r=calloc(1,sizeof(*r));
    if(!r)return NULL;
    r->width=width;r->height=height;r->start=now;
    AVIFileInit();
    CLSID handler={0x00020000,0x0000,0x0000,{0xc0,0,0,0,0,0,0,0x46}};
    if(FAILED(AVIFileOpenW(&r->file,path,OF_CREATE|OF_WRITE|OF_SHARE_EXCLUSIVE,&handler)))goto fail;
    AVISTREAMINFOW info={0};
    info.fccType=streamtypeVIDEO;
    info.fccHandler=mmioFOURCC('M','J','P','G');
    info.dwRate=10;info.dwScale=1;
    info.dwQuality=(DWORD)-1;
    SetRect(&info.rcFrame,0,0,width,height);
    if(FAILED(AVIFileCreateStreamW(r->file,&r->stream,&info)))goto fail;
    BITMAPINFOHEADER fmt={.biSize=sizeof(fmt),.biWidth=(LONG)width,.biHeight=(LONG)height,
        .biPlanes=1,.biBitCount=24,.biCompression=info.fccHandler,.biSizeImage=width*height*3};
    if(FAILED(AVIStreamSetFormat(r->stream,0,&fmt,sizeof(fmt))))goto fail;
    return r;
fail:
    rd_record_finish(&r);
    return NULL;
}
int rd_record_tick(rd_record *r,ULONGLONG now) {
    if (!r||!r->size)return 0;
    if (r->failed)return -1;
    ULONGLONG due=(now-r->start)/100+1;
    /* Don't queue a large burst of duplicate samples after system sleep. */
    if(due>(ULONGLONG)r->count+20) {
        due=r->count+1;
        r->start=now-(ULONGLONG)r->count*100;
    }
    while((ULONGLONG)r->count<due) {
        if(r->bytes+r->size+32>1800000000 ||
           FAILED(AVIStreamWrite(r->stream,r->count,1,r->jpeg,(LONG)r->size,AVIIF_KEYFRAME,NULL,NULL))) {
            r->failed=1;
            return -1;
        }
        r->bytes+=r->size+32;
        r->count++;
    }
    return 0;
}
int rd_record_write(rd_record *r,const void *frame,size_t size,unsigned w,unsigned h,ULONGLONG now) {
    if(!r)return 0;
    const uint8_t *jpeg=frame;
    if(!jpeg || size<4 || size>RD_MAX_PAYLOAD || jpeg[0]!=0xff || jpeg[1]!=0xd8 ||
       w!=r->width || h!=r->height)return -1;
    if(size>r->capacity) {
        uint8_t *tmp=realloc(r->jpeg,size);
        if(!tmp)return -1;
        r->jpeg=tmp;
        r->capacity=size;
    }
    memcpy(r->jpeg,jpeg,size);
    r->size=size;
    return rd_record_tick(r,now);
}
