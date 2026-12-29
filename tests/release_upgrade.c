/* Use a fresh ZIP copy by default. The separate MSI variant only runs on a
 * disposable GitHub runner and only tests its own per-user installation. */
#define UNICODE
#include <windows.h>
#include <commctrl.h>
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
/* Write a restrictive policy using the old UI. After an upgrade, verify
 * both choices and the presence (but never the value) of the saved key. */
static int access_settings(HWND client,int save) {
    HWND host=GetDlgItem(client,3300);
    CHECK(host&&PostMessageW(host,WM_COMMAND,1130,0));
    HWND dialog=NULL;
    for(int i=0;i<200;i++) {
        dialog=visible(L"#32770");
        if(dialog&&GetDlgItem(dialog,1814))break;
        Sleep(25);
    }
    CHECK(dialog&&GetDlgItem(dialog,1814));
    if(save>0) {
        for(int i=1811;i<=1812;i++)
            CHECK(SendDlgItemMessageW(dialog,i,WM_SETTEXT,0,(LPARAM)L"test-upgrade-policy"));
        CHECK(SendDlgItemMessageW(dialog,1814,CB_SETCURSEL,1,0)==1);
        CHECK(SendDlgItemMessageW(dialog,1815,CB_SETCURSEL,2,0)==2);
    }else{
        CHECK(SendDlgItemMessageW(dialog,1814,CB_GETCURSEL,0,0)==1);
        CHECK(SendDlgItemMessageW(dialog,1815,CB_GETCURSEL,0,0)==(save<0?1:2));
        CHECK(IsWindowEnabled(GetDlgItem(dialog,1813)));
        for(int i=1811;i<=1812;i++)CHECK(!SendDlgItemMessageW(dialog,i,WM_GETTEXTLENGTH,0,0));
    }
    SendMessageW(dialog,WM_COMMAND,save>0?IDOK:IDCANCEL,0);
    for(int i=0;i<100&&IsWindow(dialog);i++)Sleep(20);
    CHECK(!IsWindow(dialog));
    return 0;
}
/* Run only against the tabbed desktop. The same driver also handles
 * upgrades from releases which still use a modal settings window. */
static int desktop_preferences(HWND client,const wchar_t *ini){
    static const struct {int page,id;const wchar_t *key;int initial;} toggles[]={
        {2100,2140,L"previews",1},{2052,2141,L"originalSize",0},{2052,2142,L"startFullscreen",0},
        {2054,2146,L"downloads",0},{2054,2147,L"clipboard",1},{2101,2155,L"acceptPrint",1}
    };
    for(int pass=0;pass<3;pass++){
        SendMessageW(client,WM_COMMAND,1004,0);
        HWND tab=GetDlgItem(client,3400),body=GetDlgItem(tab,3401);
        CHECK(tab&&body&&IsWindowVisible(body));
        for(size_t n=0;n<ARRAYSIZE(toggles);n++){
            int id=toggles[n].id,value=toggles[n].initial^(pass==2);
            SendMessageW(tab,WM_COMMAND,toggles[n].page,0);
            CHECK(IsWindowVisible(GetDlgItem(body,id))&&!!IsDlgButtonChecked(body,id)==value);
            CHECK(GetPrivateProfileIntW(L"desktop",toggles[n].key,9,ini)==(UINT)value);
            if(pass!=2){
                SendDlgItemMessageW(body,id,BM_CLICK,0,0);
                CHECK(!!IsDlgButtonChecked(body,id)!=value);
            }
        }
        SendMessageW(tab,WM_COMMAND,2053,0);
        CHECK(SendDlgItemMessageW(body,2143,TBM_GETPOS,0,0)==(pass==2?37:100));
        if(pass!=2){
            SendDlgItemMessageW(body,2143,TBM_SETPOS,TRUE,37);
            SendMessageW(body,WM_HSCROLL,TB_ENDTRACK,(LPARAM)GetDlgItem(body,2143));
        }
        SendMessageW(tab,WM_COMMAND,2051,0);
        CHECK(IsWindowVisible(GetDlgItem(body,2161))&&IsDlgButtonChecked(body,pass==2?2160:2161));
        if(pass!=2)SendDlgItemMessageW(body,2160,BM_CLICK,0,0);
        CHECK(IsDlgButtonChecked(body,2160));
        SendMessageW(body,WM_VSCROLL,SB_BOTTOM,0);
        CHECK(GetScrollPos(body,SB_VERT)>0);
        SendMessageW(body,WM_VSCROLL,SB_TOP,0);
        CHECK(!GetScrollPos(body,SB_VERT));
        SendMessageW(tab,WM_COMMAND,pass==1?IDOK:IDCANCEL,0);
        CHECK(!IsWindow(tab));
    }
    CHECK(GetPrivateProfileIntW(L"desktop",L"volume",0,ini)==37);
    CHECK(GetPrivateProfileIntW(L"updates",L"mode",9,ini)==2&&!stage_created());
    return 0;
}
static int settings_test(HWND client,const wchar_t *ini){
    int modern=0;
    for(int pass=0;pass<2;pass++){
        CHECK(PostMessageW(client,WM_COMMAND,1004,0));
        HWND dialog=NULL,tab=NULL;
        for(int i=0;i<200;i++){
            tab=GetDlgItem(client,3400);
            dialog=tab?GetDlgItem(tab,3401):visible(L"#32770");
            if(dialog&&GetDlgItem(dialog,2074)&&IsWindowVisible(dialog))break;
            Sleep(25);
        }
        CHECK(dialog&&GetDlgItem(dialog,2074));
        modern=tab!=NULL;
        SendMessageW(tab?tab:dialog,WM_COMMAND,2058,0);
        CHECK(IsDlgButtonChecked(dialog,2072)&&IsWindowVisible(GetDlgItem(dialog,2074))&&
              IsWindowEnabled(GetDlgItem(dialog,2074)));
        for(int id=2072;id>=2070;id--){
            SendDlgItemMessageW(dialog,id,BM_CLICK,0,0);
            for(int j=2070;j<=2072;j++)CHECK(!!IsDlgButtonChecked(dialog,j)==(id==j));
            wchar_t help[384]={0};
            SendDlgItemMessageW(dialog,1502,WM_GETTEXT,384,(LPARAM)help);
            CHECK(wcsstr(help,id==2072?L"отключены":id==2071?L"перезапустим":L"согласие"));
        }
        if(pass)SendDlgItemMessageW(dialog,2072,BM_CLICK,0,0);
        SendMessageW(tab?tab:dialog,WM_COMMAND,pass?IDOK:IDCANCEL,0);
        CHECK(GetPrivateProfileIntW(L"updates",L"mode",9,ini)==2&&!stage_created());
    }
    CHECK(!access_settings(client,1)&&!access_settings(client,0));
    if(modern)CHECK(!desktop_preferences(client,ini)&&!access_settings(client,-1));
    return 0;
}
int main(int argc,char **argv){
    CHECK(argc==2);
    int accept=!strcmp(argv[1],"ask-yes")||!strcmp(argv[1],"manual-yes");
    int ask=!strcmp(argv[1],"ask")||!strcmp(argv[1],"ask-yes");
    int settings=!strcmp(argv[1],"settings");
    int manual=settings||!strcmp(argv[1],"manual")||!strcmp(argv[1],"manual-yes");
    CHECK(ask||manual||!strcmp(argv[1],"auto"));
    wchar_t cwd[MAX_PATH],desktop_name[64],exe[MAX_PATH],ini[MAX_PATH],net[MAX_PATH];
    DWORD n=GetCurrentDirectoryW(MAX_PATH,cwd);
    CHECK(n>0&&n<MAX_PATH-85);
#ifdef RD_TEST_USER_MSI
    wchar_t local[MAX_PATH],hosted[32];
    CHECK(!strcmp(argv[1],"auto"));
    CHECK(GetEnvironmentVariableW(L"RUNNER_ENVIRONMENT",hosted,32)==13&&!wcscmp(hosted,L"github-hosted"));
    CHECK(GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH)==n&&!_wcsicmp(local,cwd));
    swprintf(exe,MAX_PATH,L"%ls\\Programs\\KodKalcor\\Remote Desktop\\rd-client.exe",cwd);
#else
    CHECK(wcsstr(cwd,L"rd-upgrade-")&&
          GetFileAttributesW(L"isolated-test")!=INVALID_FILE_ATTRIBUTES);
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA",cwd)&&SetEnvironmentVariableW(L"APPDATA",cwd));
    swprintf(exe,MAX_PATH,L"%ls\\bin\\rd-client.exe",cwd);
#endif
    swprintf(desktop_name,64,L"UpdateTest%lu%llu",GetCurrentProcessId(),GetTickCount64());
    HDESK desktop=CreateDesktopW(desktop_name,NULL,NULL,0,GENERIC_ALL,NULL);
    CHECK(desktop&&SetThreadDesktop(desktop));
    CHECK(CreateDirectoryW(L"RemoteDesktop",NULL));
    swprintf(ini,MAX_PATH,L"%ls\\RemoteDesktop\\settings.ini",cwd);
    swprintf(net,MAX_PATH,L"%ls\\RemoteDesktop\\network.ini",cwd);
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
    int success=0,stage=0,clicked=0,approved=0;
    for(int i=0;i<1800;i++){
        Sleep(80);
        HWND client=visible(L"RemoteDesktopUI"),popup=visible(L"#32770");
        if(client)main=client;
        stage|=stage_created();
        int restarted=WaitForSingleObject(pi.hProcess,0)==WAIT_OBJECT_0;
        if(settings&&client){
            CHECK(!stage&&!restarted&&!settings_test(client,ini));
            success=1;break;
        }
        HWND settings_tab=client?GetDlgItem(client,3400):NULL;
        if(!popup&&manual&&clicked==1&&settings_tab&&IsWindowVisible(settings_tab))
            popup=GetDlgItem(settings_tab,3401);
        if(popup){
            wchar_t caption[128]={0};
            GetWindowTextW(popup,caption,128);
            if(manual&&clicked==1&&GetDlgItem(popup,2074)){
                SendMessageW(settings_tab?settings_tab:popup,WM_COMMAND,2058,0);
                CHECK(IsDlgButtonChecked(popup,2072)&&IsWindowVisible(GetDlgItem(popup,2074))&&
                      IsWindowEnabled(GetDlgItem(popup,2074)));
                CHECK(!stage&&!restarted);
                clicked=2;
                SendDlgItemMessageW(popup,2074,BM_CLICK,0,0);
                continue;
            }
            if((ask||clicked==2)&&!wcscmp(caption,L"Обновление Remote Desktop")){
                if(approved)continue;
                if(accept){
                    CHECK(!stage&&!restarted);
                    approved=1;
                    PostMessageW(popup,WM_COMMAND,IDYES,0);
                    continue;
                }
                CHECK(!stage&&!restarted);
                PostMessageW(popup,WM_COMMAND,IDNO,0);
                Sleep(700);CHECK(!stage_created());success=1;break;
            }
            if((approved||(!ask&&!manual))&&!wcscmp(caption,L"Обновление завершено")){
                CHECK(restarted&&stage);
                PostMessageW(popup,WM_COMMAND,IDOK,0);
                Sleep(500);
                if(manual&&accept){
                    for(int i=0;i<100&&!visible(L"RemoteDesktopUI");i++)Sleep(50);
                    main=visible(L"RemoteDesktopUI");
                    CHECK(main&&!access_settings(main,0));
                    puts("Saved view-only access, ID policy and personal key survived upgrade");
                }
                success=1;break;
            }
            fprintf(stderr,"Unexpected dialog during upgrade\n");break;
        }
        if(manual&&!clicked&&client&&GetTickCount64()-start>=14000){
            CHECK(!stage&&!restarted);
            if(accept){
                CHECK(!access_settings(client,1));
                clicked=1;
                PostMessageW(client,WM_COMMAND,1004,0);
                continue;
            }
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
    if(ask||manual)CHECK(GetPrivateProfileIntW(L"updates",L"mode",9,ini)==(ask?0:2));
    printf("Isolated release test passed for %s mode.\n",argv[1]);
    return 0;
}
