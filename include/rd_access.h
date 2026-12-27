#ifndef RD_ACCESS_H
#define RD_ACCESS_H
#include "rd_identity.h"
typedef struct rd_policy {
    DWORD version;
    DWORD automatic; /* 0 confirm, 1 view, 2 view and control */
    DWORD has_key,requests;
    DWORD idle_minutes,lock_on_end;
    BYTE key[16];
} rd_policy;
int rd_policy_read(rd_policy *p);
int rd_policy_write(rd_policy *p);
int rd_policy_dialog(HWND parent);
#endif
