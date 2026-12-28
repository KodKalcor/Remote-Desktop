/* Optional post-release test. Run only inside a fresh, disposable ZIP copy
 * created by check_upgrade.py. It never requests an MSI, UAC, driver or service. */
#define UNICODE
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#define CHECK(v) do{if(!(v)){fprintf(stderr,"%s failed at %d, OS error %lu\n",#v,__LINE__,GetLastError());return 1;}}while(0)
static HWND visible(const wchar_t *cls){
    HWND w=NULL;
    while((w=FindWindowExW(NULL,w,cls,NULL)))if(IsWindowVisible(w))return w;
    return NULL;
}
static int stage_created(void){
    WIN32_FIND_DATAW data;
    HANDLE list=FindFirstFileW(L"RemoteDesktop\\pkg-*",&data);
    if(list==INVALID_HANDLE_VALUE)return 0;
    FindClose(list);return 1;
}
int main(int argc,char **argv){
    CHECK(argc==2);
    int ask=!strcmp(argv[1],"ask"),manual=!strcmp(argv[1],"manual");
    CHECK(ask||manual||!strcmp(argv[1],"auto"));
    wchar_t cwd[MAX_PATH],desktop_name[64],exe[MAX_PATH],ini[MAX_PATH],net[MAX_PATH];
    DWORD n=GetCurrentDirectoryW(MAX_PATH,cwd);
    CHECK(n>0&&n<MAX_PATH-85&&wcsstr(cwd,L"rd-upgrade-")&&
          GetFileAttributesW(L"isolated-test")!=INVALID_FILE_ATTRIBUTES);
    swprintf(desktop_name,64,L"UpdateTest%lu%llu",GetCurrentProcessId(),GetTickCount64());
    HDESK desktop=CreateDesktopW(desktop_name,NULL,NULL,0,GENERIC_ALL,NULL);
    CHECK(desktop&&SetThreadDesktop(desktop));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA",cwd)&&SetEnvironmentVariableW(L"APPDATA",cwd));
    CHECK(CreateDirectoryW(L"RemoteDesktop",NULL));
    swprintf(ini,MAX_PATH,L"%ls\\RemoteDesktop\\settings.ini",cwd);
    swprintf(net,MAX_PATH,L"%ls\\RemoteDesktop\\network.ini",cwd);
    swprintf(exe,MAX_PATH,L"%ls\\bin\\rd-client.exe",cwd);
    /* Invalid personal endpoint keeps the ID service offline throughout. */
    CHECK(WritePrivateProfileStringW(L"connection",L"relay",L"@offline-test",net));
    CHECK(WritePrivateProfileStringW(L"desktop",L"trayAsked",L"1",ini));
    if(ask||manual)CHECK(WritePrivateProfileStringW(L"updates",L"mode",ask?L"0":L"2",ini));
    HANDLE job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION policy={0};
    policy.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    CHECK(job&&SetInformationJobObject(job,JobObjectExtendedLimitInformation,&policy,sizeof(policy)));
    CHECK(AssignProcessToJobObject(job,GetCurrentProcess()));
    STARTUPINFOW si={.cb=sizeof(si),.lpDesktop=desktop_name};PROCESS_INFORMATION pi={0};
    CHECK(CreateProcessW(exe,NULL,NULL,NULL,FALSE,0,NULL,cwd,&si,&pi));
    CloseHandle(pi.hThread);
    ULONGLONG start=GetTickCount64();
    HWND main=NULL;
    int success=0,stage=0;
    for(int i=0;i<1800;i++){
        Sleep(80);
        HWND client=visible(L"RemoteDesktopUI"),popup=visible(L"#32770");
        if(client)main=client;
        stage|=stage_created();
        int restarted=WaitForSingleObject(pi.hProcess,0)==WAIT_OBJECT_0;
        if(popup){
            wchar_t caption[128]={0};
            GetWindowTextW(popup,caption,128);
            if(ask&&!wcscmp(caption,L"Обновление Remote Desktop")){
                CHECK(!stage&&!restarted);
                PostMessageW(popup,WM_COMMAND,IDNO,0);
                Sleep(700);CHECK(!stage_created());success=1;break;
            }
            if(!ask&&!manual&&!wcscmp(caption,L"Обновление завершено")){
                CHECK(restarted&&stage);
                PostMessageW(popup,WM_COMMAND,IDOK,0);
                Sleep(500);success=1;break;
            }
            fprintf(stderr,"Unexpected dialog during upgrade\n");break;
        }
        if(manual&&client&&GetTickCount64()-start>=14000){
            CHECK(!stage&&!restarted);
            success=1;break;
        }
        if(!restarted&&GetTickCount64()-start>45000&&!stage){
            fprintf(stderr,"No release was staged. Check the public channel or CDN cache.\n");break;
        }
    }
    if(main&&IsWindow(main))PostMessageW(main,WM_CLOSE,0,0);
    for(int i=0;i<30&&main&&IsWindow(main);i++)Sleep(100);
    CloseHandle(pi.hProcess);
    CHECK(success);
    printf("Isolated release test passed for %s mode.\n",argv[1]);
    return 0;
}
