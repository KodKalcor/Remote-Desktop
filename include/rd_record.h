#ifndef RD_RECORD_H
#define RD_RECORD_H
#include "rd_session.h"

typedef struct rd_record rd_record;
rd_record *rd_record_create(const wchar_t *path,unsigned width,unsigned height,ULONGLONG now);
rd_record *rd_auto_record(int incoming,unsigned width,unsigned height,ULONGLONG now);
int rd_record_folder(wchar_t path[MAX_PATH]);
int rd_record_default_folder(wchar_t path[MAX_PATH]);
int rd_record_get_folder(wchar_t path[MAX_PATH]);
int rd_record_save_folder(const wchar_t *path);
int rd_record_write(rd_record *r,const void *frame,size_t size,unsigned w,unsigned h,ULONGLONG now);
int rd_record_tick(rd_record *r,ULONGLONG now);
int rd_record_finish(rd_record **r);
#endif
