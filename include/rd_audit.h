#ifndef RD_AUDIT_H
#define RD_AUDIT_H
#include "rd_session.h"
#include "rd_activity.h"
void rd_audit(enum rd_event kind,unsigned rights,unsigned tool,const char *id);
int rd_audit_read(rd_activity *log);
void rd_audit_dialog(HWND owner);
#endif
