#include "rd_local.h"
#include "rd_identity.h"
#include <wincrypt.h>
#include <stddef.h>
#include <stdio.h>

int rd_desktop_flag(const wchar_t *key,int fallback){
    wchar_t file[MAX_PATH];
    if(rd_profile_path(file,L"settings.ini"))return fallback;
    return GetPrivateProfileIntW(L"desktop",key,fallback,file)==1;
}

int rd_local_read(const wchar_t *file,void *data,size_t cap,size_t *used){
    wchar_t path[MAX_PATH];
    if(!data||!used||!cap||cap>MAXDWORD||rd_profile_path(path,file))return -1;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?1:-1;
    BY_HANDLE_FILE_INFORMATION info;
    DWORD count=0;
    int ok=GetFileInformationByHandle(h,&info)&&!(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))
        &&!info.nFileSizeHigh&&info.nFileSizeLow<=cap&&ReadFile(h,data,info.nFileSizeLow,&count,NULL)
        &&count==info.nFileSizeLow;
    CloseHandle(h);*used=count;
    return ok?0:-1;
}
int rd_local_write(const wchar_t *file,const void *data,size_t n){
    wchar_t path[MAX_PATH],temp[MAX_PATH];
    if(!data||!n||n>MAXDWORD||rd_profile_path(path,file)||wcslen(path)>MAX_PATH-20)return -1;
    swprintf(temp,MAX_PATH,L"%ls.%08lx.%08lx",path,GetCurrentProcessId(),GetCurrentThreadId());
    HANDLE h=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return -1;
    DWORD size=0;
    int ok=WriteFile(h,data,(DWORD)n,&size,NULL)&&size==n&&FlushFileBuffers(h);
    CloseHandle(h);
    if(ok&&MoveFileExW(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return 0;
    DeleteFileW(temp);return -1;
}
int rd_local_delete(const wchar_t *file){
    wchar_t path[MAX_PATH];
    if(rd_profile_path(path,file))return -1;
    return DeleteFileW(path)||GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
}
int rd_secret_save(const wchar_t *file,const void *data,size_t n){
    if(!n||n>8192)return -1;
    DATA_BLOB raw={(DWORD)n,(BYTE *)data},wrapped={0};
    DATA_BLOB context={(DWORD)(wcslen(file)*sizeof(wchar_t)),(BYTE *)file};
    if(!CryptProtectData(&raw,L"Remote Desktop",&context,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&wrapped))return -1;
    int rc=rd_local_write(file,wrapped.pbData,wrapped.cbData);
    SecureZeroMemory(wrapped.pbData,wrapped.cbData);LocalFree(wrapped.pbData);
    return rc;
}
int rd_secret_load(const wchar_t *file,void *data,size_t n){
    BYTE bytes[16384];
    size_t size=0;
    int rc=rd_local_read(file,bytes,sizeof(bytes),&size);
    if(rc)return rc;
    DATA_BLOB wrapped={(DWORD)size,bytes},raw={0};
    DATA_BLOB context={(DWORD)(wcslen(file)*sizeof(wchar_t)),(BYTE *)file};
    if(!CryptUnprotectData(&wrapped,NULL,&context,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&raw))return -1;
    rc=raw.cbData==n?0:-1;
    if(!rc)memcpy(data,raw.pbData,n);
    SecureZeroMemory(raw.pbData,raw.cbData);LocalFree(raw.pbData);
    return rc;
}
