/* Compile the real staging and file replacement routines only in this test
 * executable. No test hooks or fixture download URLs in rd-client. */
#include "../src/rd_updates.c"
static int cancel_and_restart(const wchar_t *root){
    if(!SetEnvironmentVariableW(L"LOCALAPPDATA",root))return 0;
    HWND panel=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,NULL,NULL,NULL);
    if(!panel)return 0;
    for(int id=2070;id<=2072;id++){
        if(!CreateWindowW(L"Button",L"",WS_CHILD|BS_AUTORADIOBUTTON,0,0,0,0,
                          panel,(HMENU)(INT_PTR)id,NULL,NULL))return 0;
    }
    rd_updates_init(panel);
    rd_updates_controls(panel);
    if(u.mode!=RD_UPDATE_AUTO||!IsDlgButtonChecked(panel,2071))return 0;
    /* Hold a finished job while a session is open. Changing mode must discard
     * it even if the packaged bits have already passed verification. */
    u.thread=CreateEventW(NULL,TRUE,TRUE,NULL);
    u.fetching=u.approved=u.rc=1;
    wchar_t payload[MAX_PATH];
    if(!u.thread||!stage_dir(u.stage)||!join(payload,u.stage,ARCHIVE))return 0;
    FILE *f=new_file(payload);
    if(!f||fclose(f))return 0;
    rd_updates_tick(panel,0);
    if(!u.thread||GetFileAttributesW(payload)==INVALID_FILE_ATTRIBUTES)return 0;
    CheckRadioButton(panel,2070,2072,2072);
    if(!rd_updates_save(panel,0)||!cancelled(&u.discard)||u.mode!=RD_UPDATE_NEVER)return 0;
    rd_updates_tick(panel,1);
    if(u.thread||u.manual||u.approved||*u.stage||GetFileAttributesW(payload)!=INVALID_FILE_ATTRIBUTES)return 0;
    wchar_t orphan[MAX_PATH],keep[MAX_PATH],later[MAX_PATH];
    if(!stage_dir(orphan)||!join(payload,orphan,ARCHIVE)||!join(keep,orphan,L"notes")||
       !join(later,orphan,STAGE_FILE))return 0;
    f=new_file(payload);if(!f||fclose(f))return 0;
    f=new_file(keep);if(!f||fclose(f))return 0;
    f=new_file(later);if(!f||fclose(f))return 0;
    if(!WritePrivateProfileStringW(L"updates",L"old",orphan+wcslen(orphan)-16,u.ini))return 0;
    u=(update_state){0};
    rd_updates_init(panel);u.next=0;
    if(u.mode!=RD_UPDATE_NEVER)return 0;
    rd_updates_tick(panel,1);
    if(u.thread||GetFileAttributesW(payload)!=INVALID_FILE_ATTRIBUTES||
       GetFileAttributesW(later)!=INVALID_FILE_ATTRIBUTES||GetFileAttributesW(keep)==INVALID_FILE_ATTRIBUTES)return 0;
    KillTimer(panel,RD_UPDATE_TIMER);DestroyWindow(panel);
    puts("Default mode, cancellation, persisted manual mode and interrupted download cleanup passed");
    return 1;
}
int main(void){
    wchar_t root[MAX_PATH],bin[MAX_PATH],stage[MAX_PATH],zip[MAX_PATH],path[MAX_PATH];
    DWORD n=GetCurrentDirectoryW(MAX_PATH,root);
    if(!n||n>=MAX_PATH||!join(bin,root,L"bin")||!join(stage,root,L"stage")||
       !join(zip,stage,ARCHIVE)||!join(path,stage,STAGE_FILE))return 2;
    if(!cancel_and_restart(root))return 8;
    FILE *probe=new_file(path);
    char text[7]={0};
    if(!probe||fwrite("sample",1,6,probe)!=6||fseek(probe,0,SEEK_SET)||
        fread(text,1,6,probe)!=6||strcmp(text,"sample")||fclose(probe)||new_file(path))return 3;
    if(!join(path,bin,L"rd-mcp.exe"))return 4;
    int lock=GetFileAttributesW(L"test-lock")!=INVALID_FILE_ATTRIBUTES;
    HANDLE h=INVALID_HANDLE_VALUE;
    if(lock){
        h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(h==INVALID_HANDLE_VALUE)return 5;
    }
    FILE *locked=_wfsopen(zip,L"rb",_SH_DENYWR);
    if(!locked)return 6;
    int installed=replace_zip(bin,stage,zip,"0.0.1");
    if(lock)CloseHandle(h);
    fclose(locked);
    if(installed==lock)return 7;
    return 0;
}
