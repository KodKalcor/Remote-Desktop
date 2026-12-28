#include "rd_identity.h"
#include "rd_design.h"
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A thumbnail is created only by the explicit in-session menu command.
   It is local to this Windows user and is never part of the address book. */
enum { TW=360, TH=144, CAP=TW*TH*4 };
static int thumb_path(const char *id,wchar_t path[MAX_PATH]){
    wchar_t file[24];char digits[10];
    if(!id||rd_id_parse(id,digits))return 0;
    swprintf(file,24,L"view-%hs.dat",digits);
    return !rd_profile_path(path,file);
}
void rd_preview_remove(const char *id){
    wchar_t path[MAX_PATH];if(thumb_path(id,path))DeleteFileW(path);
}
uint64_t rd_preview_stamp(const char *id){
    wchar_t path[MAX_PATH];WIN32_FILE_ATTRIBUTE_DATA a;
    if(!thumb_path(id,path)||!GetFileAttributesExW(path,GetFileExInfoStandard,&a)||
       a.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))return 0;
    return ((uint64_t)a.ftLastWriteTime.dwHighDateTime<<32)|a.ftLastWriteTime.dwLowDateTime;
}
int rd_preview_save(const char *id,HBITMAP src){
    BITMAP bm;wchar_t path[MAX_PATH],temp[MAX_PATH];
    if(!thumb_path(id,path)||wcslen(path)>MAX_PATH-14||!src||!GetObjectW(src,sizeof(bm),&bm)||
       bm.bmWidth<1||bm.bmHeight<1)return 0;
    HDC from=CreateCompatibleDC(NULL),to=CreateCompatibleDC(NULL);
    BITMAPINFO bi={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=TW,.biHeight=-TH,
        .biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    void *bits=NULL;
    HBITMAP image=CreateDIBSection(NULL,&bi,DIB_RGB_COLORS,&bits,NULL,0);
    int ok=0;
    if(from&&to&&image&&bits){
        HGDIOBJ a=SelectObject(from,src),b=SelectObject(to,image);
        int width=min(bm.bmWidth,max(1,MulDiv(bm.bmHeight,TW,TH)));
        int height=min(bm.bmHeight,max(1,MulDiv(bm.bmWidth,TH,TW)));
        SetStretchBltMode(to,HALFTONE);SetBrushOrgEx(to,0,0,NULL);
        int drawn=StretchBlt(to,0,0,TW,TH,from,(bm.bmWidth-width)/2,(bm.bmHeight-height)/2,width,height,SRCCOPY);
        GdiFlush();SelectObject(from,a);SelectObject(to,b);
        DATA_BLOB input={CAP,bits},output={0};
        if(drawn&&CryptProtectData(&input,L"Remote Desktop",NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&output)){
            swprintf(temp,MAX_PATH,L"%ls.%08lx",path,GetCurrentProcessId());
            HANDLE file=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
            if(file!=INVALID_HANDLE_VALUE){
                DWORD written=0;
                ok=WriteFile(file,output.pbData,output.cbData,&written,NULL)&&written==output.cbData;
                CloseHandle(file);
                ok=ok&&MoveFileExW(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
                if(!ok)DeleteFileW(temp);
            }
            LocalFree(output.pbData);
        }
        SecureZeroMemory(bits,CAP);
    }
    if(image)DeleteObject(image);
    if(from)DeleteDC(from);
    if(to)DeleteDC(to);
    return ok;
}
void *rd_preview_load(const char *id){
    wchar_t path[MAX_PATH];void *data=NULL;
    if(!thumb_path(id,path))return NULL;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return NULL;
    LARGE_INTEGER n;
    if(GetFileSizeEx(h,&n)&&n.QuadPart>0&&n.QuadPart<=CAP+16384){
        DATA_BLOB input={(DWORD)n.QuadPart,malloc((size_t)n.QuadPart)},output={0};
        DWORD read=0;
        if(input.pbData&&ReadFile(h,input.pbData,input.cbData,&read,NULL)&&read==input.cbData&&
           CryptUnprotectData(&input,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&output)){
            if(output.cbData==CAP)data=output.pbData;
            else LocalFree(output.pbData);
        }
        free(input.pbData);
    }
    CloseHandle(h);return data;
}
void rd_preview_free(void *data){
    if(data){SecureZeroMemory(data,CAP);LocalFree(data);}
}
void rd_preview_paint(rd_paint *p,const void *data){
    BITMAPINFO info={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=TW,.biHeight=-TH,
        .biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    int pad=rd_px(p->window,4);
    int height=rd_px(p->window,p->h-43);
    int width=p->pixels_w-pad*2;
    if(height<=0||width<=0)return;
    int sw=min(TW,max(1,MulDiv(TH,width,height))),sh=min(TH,max(1,MulDiv(TW,height,width)));
    SetStretchBltMode(p->dc,HALFTONE);SetBrushOrgEx(p->dc,0,0,NULL);
    StretchDIBits(p->dc,pad,pad,width,height,(TW-sw)/2,(TH-sh)/2,sw,sh,data,&info,DIB_RGB_COLORS,SRCCOPY);
}
