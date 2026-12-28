#ifndef RD_BACKGROUND_H
#define RD_BACKGROUND_H
#include <windows.h>
#define RD_SERVICE_NAME L"KodKalcorRemoteDesktop"
#define RD_TRAY (WM_APP+140)
#define RD_SHOW (WM_APP+141)
#define RD_BACKGROUND_TIMER 91
#define RD_STARTUP_TIMER 92
void rd_background_init(HWND window,int startup,int enabled);
int rd_background_existing(int startup);
int rd_background_events(HWND w,UINT message,WPARAM wp,LPARAM lp,int sharing,int idle);
void rd_background_notice(const wchar_t *message);
int rd_background_receiving(void);
int rd_background_blocked(void);
void rd_background_settings(HWND w);
#endif
