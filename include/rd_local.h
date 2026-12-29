#ifndef RD_LOCAL_H
#define RD_LOCAL_H
#include <winsock2.h>
#include <windows.h>
#include <stddef.h>
/* Profile IO. Returns 1 for a missing file, 0 on success and -1 for an error. */
int rd_local_read(const wchar_t *file,void *data,size_t cap,size_t *used);
int rd_local_write(const wchar_t *file,const void *data,size_t n);
int rd_local_delete(const wchar_t *file);
int rd_desktop_flag(const wchar_t *key,int fallback);
int rd_secret_save(const wchar_t *file,const void *data,size_t n);
int rd_secret_load(const wchar_t *file,void *data,size_t n);
#endif
