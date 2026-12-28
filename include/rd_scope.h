#ifndef RD_SCOPE_H
#define RD_SCOPE_H
#include "rd_agent.h"

typedef struct rd_scope {
    HWND window;
    DWORD process,thread;
    uintptr_t token;
} rd_scope;
typedef struct rd_inspection rd_inspection;
int rd_scope_pick(HWND owner,rd_scope *scope,const rd_monitor_info *monitor);
void rd_scope_clear(rd_scope *scope);
int rd_scope_valid(const rd_scope *scope);
int rd_scope_permits(const rd_scope *scope,const rd_call *call,const rd_monitor_info *monitor,int w,int h);
int rd_inspect_begin(rd_inspection **operation,const rd_scope *scope,const rd_call *call,
                     const rd_monitor_info *monitor,int w,int h,uint32_t ticket);
int rd_inspect_result(rd_inspection **operation,rd_connection *peer,unsigned *tool);
void rd_inspect_cancel(rd_inspection **operation);
int rd_visible_labels(HWND window,DWORD pid,RECT screen,int w,int h,const char *pattern,
                      volatile LONG *cancel,char *out,size_t cap);
int rd_ocr_bgra(const uint8_t *pixels,int width,int height,char *out,size_t cap);
#endif
