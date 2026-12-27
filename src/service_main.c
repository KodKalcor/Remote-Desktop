/* LocalService tracks availability of the physical console. Network and
 * capture stay in the signed-in user's visible tray application. */
#define UNICODE
#include "rd_background.h"
#include <wtsapi32.h>
#include <shlobj.h>
#include <wchar.h>
#include <stdio.h>
static SERVICE_STATUS_HANDLE scm;
static SERVICE_STATUS state={.dwServiceType=SERVICE_WIN32_OWN_PROCESS};
static HANDLE finished;
static void publish(DWORD status) {
    state.dwCurrentState=status;
    state.dwControlsAccepted=(status==SERVICE_RUNNING||status==SERVICE_PAUSED)?
        SERVICE_ACCEPT_STOP|SERVICE_ACCEPT_SHUTDOWN|SERVICE_ACCEPT_SESSIONCHANGE:0;
    state.dwWaitHint=status==SERVICE_STOP_PENDING?3000:0;
    SetServiceStatus(scm,&state);
}
static DWORD WINAPI control(DWORD action,DWORD event,void *data,void *ctx) {
    (void)ctx;
    if(action==SERVICE_CONTROL_STOP||action==SERVICE_CONTROL_SHUTDOWN){
        publish(SERVICE_STOP_PENDING);SetEvent(finished);
    } else if(action==SERVICE_CONTROL_SESSIONCHANGE&&data) {
        WTSSESSION_NOTIFICATION *n=data;
        if(n->dwSessionId==WTSGetActiveConsoleSessionId()){
            if(event==WTS_SESSION_LOCK||event==WTS_SESSION_LOGOFF)publish(SERVICE_PAUSED);
            if(event==WTS_SESSION_UNLOCK||event==WTS_SESSION_LOGON||event==WTS_CONSOLE_CONNECT)
                publish(SERVICE_RUNNING);
        }
    } else if(action==SERVICE_CONTROL_INTERROGATE)SetServiceStatus(scm,&state);
    else return ERROR_CALL_NOT_IMPLEMENTED;
    return NO_ERROR;
}
static void WINAPI run_service(DWORD argc,wchar_t **argv) {
    (void)argc;(void)argv;
    scm=RegisterServiceCtrlHandlerExW(RD_SERVICE_NAME,control,NULL);
    if(!scm)return;
    finished=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!finished){state.dwWin32ExitCode=GetLastError();publish(SERVICE_STOPPED);return;}
    publish(SERVICE_RUNNING);
    WaitForSingleObject(finished,INFINITE);
    CloseHandle(finished);
    publish(SERVICE_STOPPED);
}
static int manage(int add) {
    wchar_t file[MAX_PATH],base[MAX_PATH],expected[MAX_PATH+80],command[MAX_PATH+4];
    DWORD n=GetModuleFileNameW(NULL,file,MAX_PATH);
    if(!n||n>=MAX_PATH||FAILED(SHGetFolderPathW(NULL,CSIDL_PROGRAM_FILES,NULL,SHGFP_TYPE_CURRENT,base)))return 2;
    swprintf(expected,ARRAYSIZE(expected),L"%ls\\KodKalcor\\Remote Desktop\\rd-service.exe",base);
    if(_wcsicmp(expected,file))return 2;
    swprintf(command,ARRAYSIZE(command),L"\"%ls\"",file);
    SC_HANDLE manager=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT|(add?SC_MANAGER_CREATE_SERVICE:0));
    if(!manager)return 3;
    int success=0;
    if(add){
        SC_HANDLE service=CreateServiceW(manager,RD_SERVICE_NAME,L"Remote Desktop · Фоновый приём",
            SERVICE_START|SERVICE_CHANGE_CONFIG|DELETE,SERVICE_WIN32_OWN_PROCESS,SERVICE_AUTO_START,
            SERVICE_ERROR_NORMAL,command,NULL,NULL,NULL,L"NT AUTHORITY\\LocalService",NULL);
        int created=service!=NULL;
        if(!service&&GetLastError()==ERROR_SERVICE_EXISTS)service=OpenServiceW(manager,RD_SERVICE_NAME,SERVICE_START);
        if(service) {
            if(created) {
                SERVICE_DESCRIPTIONW desc={L"Управляет доступностью фонового приёма в трее. При блокировке компьютера приём приостанавливается."};
                ChangeServiceConfig2W(service,SERVICE_CONFIG_DESCRIPTION,&desc);
            }
            success=StartServiceW(service,0,NULL)||GetLastError()==ERROR_SERVICE_ALREADY_RUNNING;
            if(!success&&created)DeleteService(service);
            CloseServiceHandle(service);
        }
    } else {
        SC_HANDLE service=OpenServiceW(manager,RD_SERVICE_NAME,DELETE|SERVICE_STOP);
        if(service){
            SERVICE_STATUS s;
            ControlService(service,SERVICE_CONTROL_STOP,&s);
            success=DeleteService(service);
            CloseServiceHandle(service);
        } else success=GetLastError()==ERROR_SERVICE_DOES_NOT_EXIST;
    }
    CloseServiceHandle(manager);
    return success?0:4;
}
int main(int argc,char **argv) {
    if(argc==2&&!strcmp(argv[1],"--install"))return manage(1);
    if(argc==2&&!strcmp(argv[1],"--remove"))return manage(0);
    if(argc!=1)return 2;
    SERVICE_TABLE_ENTRYW services[]={{RD_SERVICE_NAME,run_service},{NULL,NULL}};
    return StartServiceCtrlDispatcherW(services)?0:1;
}
