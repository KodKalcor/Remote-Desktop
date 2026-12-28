/* Exercise the user-side tray lifecycle on a disposable desktop. Never
 * register for startup, request elevation, or send an icon to Explorer. */
#define UNICODE
#include "rd_identity.h"
#include "rd_updates.h"
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>
static int icons,notifications;
static BOOL fake_notify(DWORD action,NOTIFYICONDATAW *icon) {
    if(action==NIM_ADD&&icon->hIcon)icons++;
    if(action==NIM_DELETE)icons--;
    if(action==NIM_MODIFY&&(icon->uFlags&NIF_INFO)&&wcsstr(icon->szInfo,RD_VERSION_W))notifications++;
    return TRUE;
}
#define Shell_NotifyIconW fake_notify
#include "../src/rd_background.c"
#define CHECK(c) do { if(!(c)){fprintf(stderr,"Background test line %d\n",__LINE__);return 1;} } while(0)
int main(void) {
    wchar_t name[80],dir[MAX_PATH],base[MAX_PATH],file[MAX_PATH];
    swprintf(name,80,L"RDTrayTest%lu%llu",GetCurrentProcessId(),GetTickCount64());
    HDESK desktop=CreateDesktopW(name,NULL,NULL,0,GENERIC_ALL,NULL);
    CHECK(desktop&&SetThreadDesktop(desktop));
    CHECK(GetTempPathW(MAX_PATH,base)&&GetTempFileNameW(base,L"rdt",0,dir));
    CHECK(DeleteFileW(dir)&&CreateDirectoryW(dir,NULL)&&SetEnvironmentVariableW(L"LOCALAPPDATA",dir));
    CHECK(rd_background_existing(1));
    CHECK(!rd_profile_path(file,L"settings.ini"));
    CHECK(WritePrivateProfileStringW(L"desktop",L"background",L"1",file));
    HWND host=CreateWindowW(L"STATIC",L"Tray",WS_OVERLAPPEDWINDOW,1,1,240,240,NULL,NULL,GetModuleHandleW(NULL),NULL);
    CHECK(host&&!rd_background_existing(1));
    rd_background_init(host,1,1);
    CHECK(!IsWindowVisible(host)&&icons==1&&rd_background_receiving());
    CHECK(WritePrivateProfileStringW(L"updates",L"mode",L"2",file));
    CHECK(WritePrivateProfileStringW(L"updates",L"receipt",RD_VERSION_W,file));
    rd_updates_init(host);
    rd_updates_tick(host,0);
    CHECK(!notifications);
    rd_updates_tick(host,1);
    rd_updates_tick(host,1);
    CHECK(notifications==1&&!IsWindowVisible(host)&&rd_background_receiving());
    KillTimer(host,RD_UPDATE_TIMER);
    CHECK(rd_background_events(host,RD_SHOW,0,0,0,1)&&IsWindowVisible(host));
    CHECK(rd_background_events(host,WM_CLOSE,0,0,0,1)&&!IsWindowVisible(host)&&IsWindow(host));
    CHECK(rd_background_events(host,WM_WTSSESSION_CHANGE,WTS_SESSION_LOCK,0,0,1));
    CHECK(rd_background_blocked()&&!rd_background_receiving());
    CHECK(rd_background_events(host,WM_WTSSESSION_CHANGE,WTS_SESSION_UNLOCK,0,0,1));
    CHECK(rd_background_receiving());
    rd_background_events(host,WM_DESTROY,0,0,0,1);
    CHECK(!icons&&!rd_background_receiving());
    DestroyWindow(host);
    DeleteFileW(file);
    *wcsrchr(file,L'\\')=0;
    RemoveDirectoryW(file);RemoveDirectoryW(dir);
    puts("Tray, close, reopen, lock, unlock and exit passed.");
    return 0;
}
