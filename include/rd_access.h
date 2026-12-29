#ifndef RD_ACCESS_H
#define RD_ACCESS_H
#include "rd_identity.h"
/* The first three values are persisted by previous releases. */
enum { RD_POLICY_CONFIRM, RD_POLICY_VIEW, RD_POLICY_CONTROL, RD_POLICY_FULL };
typedef struct rd_policy {
    DWORD version;
    DWORD automatic;
    DWORD has_key,requests;
    DWORD idle_minutes,lock_on_end;
    BYTE key[16];
} rd_policy;
int rd_policy_read(rd_policy *p);
int rd_policy_write(rd_policy *p);
int rd_policy_dialog(HWND parent);
#endif
