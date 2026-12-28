#define UNICODE
#include "rd_identity.h"
#include "rd_background.h"
#include "rd_ui.h"
#include <shellapi.h>
#include <shlobj.h>
#include <wtsapi32.h>
#include <stdio.h>
#include <wchar.h>

static int enabled,installed,background,blocked,locked,exiting,in_tray;
static HWND main_window;
static UINT recreate;
static wchar_t config[MAX_PATH],client[MAX_PATH],helper[MAX_PATH+80];
static const wchar_t startup_key[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t *mode_key(void) {return installed?L"serviceBackground":L"background";}
static int service_state(void) {
    SC_HANDLE m=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
    if(!m)return 0;
    SC_HANDLE s=OpenServiceW(m,RD_SERVICE_NAME,SERVICE_QUERY_STATUS);
    SERVICE_STATUS status={0};
    if(s){QueryServiceStatus(s,&status);CloseServiceHandle(s);}
    CloseServiceHandle(m);return status.dwCurrentState;
}
static int startup_entry(int add) {
    HKEY key;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,startup_key,0,NULL,0,KEY_SET_VALUE,NULL,&key,NULL))return 0;
    wchar_t cmd[MAX_PATH+20];
    swprintf(cmd,ARRAYSIZE(cmd),L"\"%ls\" --tray",client);
    LONG rc=add?RegSetValueExW(key,RD_SERVICE_NAME,0,REG_SZ,(BYTE*)cmd,(DWORD)((wcslen(cmd)+1)*sizeof(*cmd))):
                RegDeleteValueW(key,RD_SERVICE_NAME);
    RegCloseKey(key);return !rc||(!add&&rc==ERROR_FILE_NOT_FOUND);
}
static void tray(int add) {
    NOTIFYICONDATAW icon={.cbSize=sizeof(icon),.hWnd=main_window,.uID=1,
        .uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE,.uCallbackMessage=RD_TRAY};
    icon.hIcon=LoadIconW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(101));
    wcscpy(icon.szTip,blocked?L"Remote Desktop · Приём приостановлен":L"Remote Desktop · Открыть или выйти");
    if(add)in_tray=Shell_NotifyIconW(in_tray?NIM_MODIFY:NIM_ADD,&icon);
    else if(in_tray){Shell_NotifyIconW(NIM_DELETE,&icon);in_tray=0;}
}
static void restore(void) {
    ShowWindow(main_window,SW_RESTORE);
    SetForegroundWindow(main_window);
}
static int elevate(HWND parent,int add) {
    SHELLEXECUTEINFOW s={.cbSize=sizeof(s),.fMask=SEE_MASK_NOCLOSEPROCESS,.hwnd=parent,
        .lpVerb=L"runas",.lpFile=helper,.lpParameters=add?L"--install":L"--remove",.nShow=SW_HIDE};
    if(!ShellExecuteExW(&s)||!s.hProcess)return 0;
    DWORD result=1;
    if(WaitForSingleObject(s.hProcess,15000)==WAIT_OBJECT_0)GetExitCodeProcess(s.hProcess,&result);
    CloseHandle(s.hProcess);
    return result==0;
}
static void refresh(void) {
    DWORD sid=0;
    int paused=locked;
    if(background&&installed) {
        ProcessIdToSessionId(GetCurrentProcessId(),&sid);
        paused|=service_state()!=SERVICE_RUNNING||sid!=WTSGetActiveConsoleSessionId();
    }
    if(blocked!=paused||(!in_tray&&background)) {
        blocked=paused;
        if(background)tray(1);
    }
}
void rd_background_notice(const wchar_t *message){
    if(!in_tray||!message||!main_window)return;
    NOTIFYICONDATAW icon={.cbSize=sizeof(icon),.hWnd=main_window,.uID=1,.uFlags=NIF_INFO,.dwInfoFlags=NIIF_INFO};
    wcscpy(icon.szInfoTitle,L"Remote Desktop");
    swprintf(icon.szInfo,ARRAYSIZE(icon.szInfo),L"%.240ls",message);
    Shell_NotifyIconW(NIM_MODIFY,&icon);
}
int rd_background_receiving(void){return enabled&&background&&in_tray&&!blocked;}
int rd_background_blocked(void){return enabled&&blocked;}
static void set_background(HWND parent,int add) {
    if(installed&&!elevate(parent,add)){
        MessageBoxW(parent,L"Служба не изменена. Проверьте права администратора.",L"Remote Desktop",MB_ICONWARNING);return;
    }
    if(!startup_entry(add)||!WritePrivateProfileStringW(L"desktop",mode_key(),add?L"1":L"0",config)) {
        if(add)startup_entry(0);
        MessageBoxW(parent,L"Не удалось сохранить автозапуск. Проверьте настройки Windows.",L"Remote Desktop",MB_ICONWARNING);
        return;
    }
    background=add;
    tray(add);refresh();
    if(add&&!in_tray)MessageBoxW(parent,L"Значок недоступен. Окно останется открытым.",L"Remote Desktop",MB_ICONWARNING);
}
void rd_background_settings(HWND w) {
    if(!enabled){
        MessageBoxW(w,L"Откройте настройки в основном окне Remote Desktop.",L"Remote Desktop",MB_ICONINFORMATION);return;
    }
    int running=background&&(!installed||service_state()==SERVICE_RUNNING||service_state()==SERVICE_PAUSED);
    const wchar_t *prompt=running?
        (installed?L"Удалить фоновую службу Windows и отключить автозапуск? Фоновый приём для других пользователей этого ПК также остановится.":L"Отключить запуск при входе и работу в трее?"):
        (installed?L"Установить фоновую службу Remote Desktop?\n\nПри входе в Windows приложение будет запускаться в трее. Закрытие окна сохранит приём запросов. При блокировке ПК приём приостановится.\n\nДля входа по паролю без подтверждения откройте «Пароль и доступ».":
        L"Запускать Remote Desktop при входе и оставлять в трее после закрытия окна?\n\nВ переносной версии путь к программе должен оставаться прежним. Для установки системной службы используйте MSI.\n\nДля входа по паролю без подтверждения откройте «Пароль и доступ».");
    int answer=MessageBoxW(w,prompt,L"Remote Desktop · Фоновый приём",MB_YESNOCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2);
    if(answer==IDYES)set_background(w,!running);
    if(answer==IDNO||(answer==IDYES&&background!=running))WritePrivateProfileStringW(L"desktop",installed?L"serviceAsked":L"trayAsked",L"1",config);
}
int rd_background_existing(int startup) {
    if(rd_profile_path(config,L"settings.ini"))return startup;
    if(startup&&!GetPrivateProfileIntW(L"desktop",L"background",0,config)&&
       !GetPrivateProfileIntW(L"desktop",L"serviceBackground",0,config))return 1;
    HWND other=FindWindowW(L"RemoteDesktopUI",NULL);
    while(other){
        if(GetPropW(other,L"RD.Primary")){
            if(!startup)PostMessageW(other,RD_SHOW,0,0);
            return 1;
        }
        other=FindWindowExW(NULL,other,L"RemoteDesktopUI",NULL);
    }
    return 0;
}
void rd_background_init(HWND w,int startup,int normal) {
    DWORD n=GetModuleFileNameW(NULL,client,MAX_PATH);
    if(!normal||!n||n>=MAX_PATH||rd_profile_path(config,L"settings.ini"))return;
    main_window=w;enabled=1;
    SetPropW(w,L"RD.Primary",(HANDLE)1);
    wchar_t base[MAX_PATH],expected[MAX_PATH+80];
    if(SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_PROGRAM_FILES,NULL,SHGFP_TYPE_CURRENT,base))){
        swprintf(expected,ARRAYSIZE(expected),L"%ls\\KodKalcor\\Remote Desktop\\rd-client.exe",base);
        installed=!_wcsicmp(client,expected);
        swprintf(helper,ARRAYSIZE(helper),L"%ls\\KodKalcor\\Remote Desktop\\rd-service.exe",base);
    }
    recreate=RegisterWindowMessageW(L"TaskbarCreated");
    WTSRegisterSessionNotification(w,NOTIFY_FOR_THIS_SESSION);
    background=GetPrivateProfileIntW(L"desktop",mode_key(),0,config)==1;
    refresh();
    SetTimer(w,RD_BACKGROUND_TIMER,1000,NULL);
    if(startup&&in_tray)SetPropW(w,L"RD.TrayStart",(HANDLE)1);
    if(!startup&&!GetPrivateProfileIntW(L"desktop",installed?L"serviceAsked":L"trayAsked",0,config))
        SetTimer(w,RD_STARTUP_TIMER,380,NULL);
}
int rd_background_events(HWND w,UINT m,WPARAM a,LPARAM b,int sharing,int idle) {
    if(!enabled)return 0;
    if(m==WM_DESTROY){
        tray(0);WTSUnRegisterSessionNotification(w);RemovePropW(w,L"RD.Primary");RemovePropW(w,L"RD.TrayStart");enabled=0;
    }else if(m==RD_SHOW){restore();return 1;}
    else if(m==WM_WTSSESSION_CHANGE) {
        if(a==WTS_SESSION_LOCK||a==WTS_CONSOLE_DISCONNECT)locked=1;
        if(a==WTS_SESSION_UNLOCK||a==WTS_CONSOLE_CONNECT)locked=0;
        refresh();return 1;
    }else if(m==WM_TIMER&&a==RD_BACKGROUND_TIMER){refresh();return 1;}
    else if(m==WM_TIMER&&a==RD_STARTUP_TIMER){
        KillTimer(w,RD_STARTUP_TIMER);
        if(!sharing&&idle&&IsWindowEnabled(w))rd_background_settings(w);
        return 1;
    }else if(recreate&&m==recreate&&background){
        in_tray=0;tray(1);if(!in_tray)restore();return 1;
    }else if(m==RD_TRAY) {
        if(b==WM_LBUTTONUP)restore();
        if(b==WM_RBUTTONUP) {
            POINT p;GetCursorPos(&p);
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,1,L"Открыть Remote Desktop");
            AppendMenuW(menu,MF_SEPARATOR,0,NULL);
            AppendMenuW(menu,MF_STRING,2,L"Завершить сеансы и выйти");
            SetForegroundWindow(w);
            int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,w,NULL);
            DestroyMenu(menu);
            if(cmd==1)restore();
            if(cmd==2){exiting=1;PostMessageW(w,WM_CLOSE,0,0);}
        }
        return 1;
    }else if(m==WM_CLOSE&&background&&in_tray&&!exiting){
        if(!idle)SendMessageW(w,WM_COMMAND,RD_UI_BTN_DISCONNECT,0);
        if(sharing)SendMessageW(GetDlgItem(w,3300),WM_COMMAND,1111,0);
        ShowWindow(w,SW_HIDE);return 1;
    }
    return 0;
}
