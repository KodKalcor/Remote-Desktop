#ifndef UNICODE
#define UNICODE
#endif
#include "rd_identity.h"
#include "rd_updates.h"
#include "rd_background.h"
#include "rd_design.h"
#include <bcrypt.h>
#include <winhttp.h>
#include <shlobj.h>
#include <shellapi.h>
#include <wchar.h>
#include <stdlib.h>
#include <share.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>

#define RECHECK (6ULL*60*60*1000)
#define STAGE_FILE L"RemoteDesktop.updates"
#define SETUP L"package.msi"
#define ARCHIVE L"package.zip"
#define RUNNER L"installer.exe"
static const char *packages[]={"win64.zip","win64-user.msi","win64.msi"};
static DWORD kind(const wchar_t *exe) {
    wchar_t path[MAX_PATH],base[MAX_PATH];
    for(int i=1;i<=2;i++){
        if(FAILED(SHGetFolderPathW(NULL,i==1?CSIDL_LOCAL_APPDATA:CSIDL_PROGRAM_FILES,NULL,SHGFP_TYPE_CURRENT,base))||
            wcslen(base)>MAX_PATH-64)continue;
        swprintf(path,MAX_PATH,L"%ls%ls\\KodKalcor\\Remote Desktop\\rd-client.exe",base,i==1?L"\\Programs":L"");
        if(!_wcsicmp(path,exe))return i;
    }
    return 0;
}
static int join(wchar_t path[MAX_PATH],const wchar_t *dir,const wchar_t *leaf){
    if(wcslen(dir)+wcslen(leaf)+2>MAX_PATH)return 0;
    swprintf(path,MAX_PATH,L"%ls\\%ls",dir,leaf);return 1;
}
static int under(wchar_t *s) {
    wchar_t *p=wcsrchr(s,L'\\');
    if(!p||p<=s+2)return 0;
    *p=0;return 1;
}
static int allowed(const wchar_t *host){
    return !_wcsicmp(host,L"raw.githubusercontent.com")||!_wcsicmp(host,L"github.com")||
           !_wcsicmp(host,L"release-assets.githubusercontent.com")||!_wcsicmp(host,L"objects.githubusercontent.com");
}
/* No shell, credentials, executable names or mirror URLs from the channel. */
static int cancelled(volatile LONG *stop){
    return stop&&InterlockedCompareExchange(stop,0,0)!=0;
}
static size_t download(const char *url,FILE *file,char *memory,DWORD limit,volatile LONG *stop) {
    if(cancelled(stop))return 0;
    wchar_t address[8192];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,url,-1,address,ARRAYSIZE(address)))return 0;
    HINTERNET session=WinHttpOpen(L"RemoteDesktop/" RD_VERSION_W,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session)return 0;
    WinHttpSetTimeouts(session,6000,8000,10000,30000);
    size_t result=0;
    for(int redirects=0;redirects<4&&!cancelled(stop);redirects++){
        wchar_t host[128];
        URL_COMPONENTS c={.dwStructSize=sizeof(c),.lpszHostName=host,.dwHostNameLength=ARRAYSIZE(host),.dwUrlPathLength=(DWORD)-1};
        if(!WinHttpCrackUrl(address,0,0,&c)||c.nScheme!=INTERNET_SCHEME_HTTPS||c.nPort!=443||!allowed(host)||
            !c.lpszUrlPath||*c.lpszUrlPath!=L'/')break;
        HINTERNET con=WinHttpConnect(session,host,443,0);
        if(!con)break;
        HINTERNET req=WinHttpOpenRequest(con,L"GET",c.lpszUrlPath,NULL,WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH);
        DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER,status=0,size=sizeof(status);
        int next=0;
        if(req&&WinHttpSetOption(req,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy))&&
            WinHttpSendRequest(req,WINHTTP_NO_ADDITIONAL_HEADERS,0,NULL,0,0,0)&&WinHttpReceiveResponse(req,NULL)&&
            WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&size,NULL)){
            if(status==301||status==302||status==303||status==307||status==308){
                size=sizeof(address);
                next=WinHttpQueryHeaders(req,WINHTTP_QUERY_LOCATION,NULL,address,&size,NULL);
            }else if(status==200){
                unsigned char buf[32768];DWORD at=0,n;
                while(!cancelled(stop)&&WinHttpReadData(req,buf,sizeof(buf),&n)){
                    if(cancelled(stop))break;
                    if(!n){result=at;break;}
                    if(n>limit-at)break;
                    if(file){if(fwrite(buf,1,n,file)!=n)break;}
                    else memcpy(memory+at,buf,n);
                    at+=n;
                }
            }
        }
        if(req)WinHttpCloseHandle(req);
        WinHttpCloseHandle(con);
        if(!next)break;
    }
    WinHttpCloseHandle(session);return result;
}
int rd_update_probe(const char *target){
    char content[RD_MANIFEST_MAX];
    size_t n=download(RD_CHANNEL,NULL,content,sizeof(content),NULL);
    rd_release release;
    int rc=rd_check_release("0.0.0",target,content,n,&release);
    if(rc!=1)return 1;
    FILE *f=tmpfile();
    if(!f)return 2;
    int ok=download(release.url,f,NULL,release.size,NULL)==release.size&&rd_package_matches(&release,f);
    fclose(f);
    if(ok)printf("Trusted %s %s %u bytes\n",release.version,target,release.size);
    return ok?0:3;
}
typedef struct {
    HWND owner;
    wchar_t ini[MAX_PATH],exe[MAX_PATH],stage[MAX_PATH],status[240];
    int product,mode,manual,fetching,approved,rc;
    volatile LONG discard;
    ULONGLONG next;
    rd_release release;
    char manifest[RD_MANIFEST_MAX];
    size_t length;
    HANDLE thread;
} update_state;
static update_state u;
static int stage_dir(wchar_t path[MAX_PATH]){
    wchar_t tag[24];
    unsigned long long random=0;
    if(BCryptGenRandom(NULL,(PUCHAR)&random,sizeof(random),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return 0;
    swprintf(tag,ARRAYSIZE(tag),L"pkg-%016llx",random);
    wchar_t fresh[MAX_PATH];
    if(rd_profile_path(fresh,tag)||wcslen(fresh)>=MAX_PATH-60||!CreateDirectoryW(fresh,NULL))return 0;
    wcscpy(path,fresh);return 1;
}
static void clean(const wchar_t *dir) {
    static const wchar_t *names[]={SETUP,ARCHIVE,STAGE_FILE,RUNNER};
    wchar_t path[MAX_PATH];
    if(!*dir)return;
    DWORD attrs=GetFileAttributesW(dir);
    if(attrs==INVALID_FILE_ATTRIBUTES||!(attrs&FILE_ATTRIBUTE_DIRECTORY)||(attrs&FILE_ATTRIBUTE_REPARSE_POINT))return;
    for(unsigned i=0;i<ARRAYSIZE(names);i++)if(join(path,dir,names[i]))DeleteFileW(path);
    RemoveDirectoryW(dir);
}
static FILE *new_file(const wchar_t *path){
    /* Exclusive fopen mode ("x") isn't implemented in every Windows CRT. */
    int fd=-1;
    if(_wsopen_s(&fd,path,_O_CREAT|_O_EXCL|_O_BINARY|_O_RDWR|_O_NOINHERIT,_SH_DENYRW,
                 _S_IREAD|_S_IWRITE)||fd<0)return NULL;
    FILE *file=_wfdopen(fd,L"w+b");
    if(!file)_close(fd);
    return file;
}
static DWORD WINAPI fetch_job(void *unused) {
    (void)unused;
    if(!u.fetching){
        u.length=download(RD_CHANNEL,NULL,u.manifest,sizeof(u.manifest),&u.discard);
        u.rc=rd_check_release(RD_VERSION,packages[u.product],u.manifest,u.length,&u.release);
        return 0;
    }
    u.rc=-1;
    wchar_t path[MAX_PATH];
    if(cancelled(&u.discard)||!stage_dir(u.stage)||!join(path,u.stage,STAGE_FILE))return 0;
    /* Leave a bounded cleanup record even if Windows exits mid-download. */
    if(!WritePrivateProfileStringW(L"updates",L"old",u.stage+wcslen(u.stage)-16,u.ini))return 0;
    FILE *file=new_file(path);
    if(!file)return 0;
    int saved=fwrite(u.manifest,1,u.length,file)==u.length;
    if(fclose(file)||!saved||!join(path,u.stage,u.product?SETUP:ARCHIVE))return 0;
    file=new_file(path);
    if(!file)return 0;
    if(download(u.release.url,file,NULL,u.release.size,&u.discard)==u.release.size&&
       !cancelled(&u.discard)&&rd_package_matches(&u.release,file))u.rc=1;
    if(fclose(file))u.rc=-1;
    return 0;
}
static int launch_worker(void){
    wchar_t path[MAX_PATH];
    if(!join(path,u.stage,RUNNER)||!CopyFileW(u.exe,path,TRUE))return 0;
    /* Inherit two explicit handles only. No path, URL or process is accepted from a remote peer. */
    HANDLE self=NULL,ready=NULL;
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    if(!DuplicateHandle(GetCurrentProcess(),GetCurrentProcess(),GetCurrentProcess(),&self,
        SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,TRUE,0))return 0;
    ready=CreateEventW(&sa,TRUE,FALSE,NULL);
    HANDLE handles[]={self,ready};
    STARTUPINFOEXW si={.StartupInfo.cb=sizeof(si)};PROCESS_INFORMATION pi={0};
    SIZE_T size=0;int ok=0;
    InitializeProcThreadAttributeList(NULL,1,0,&size);
    si.lpAttributeList=calloc(1,size);
    if(ready&&si.lpAttributeList&&InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&size)){
        wchar_t cmd[512];
        swprintf(cmd,ARRAYSIZE(cmd),L"\"%ls\" --finish-update %llu %llu %d",path,(unsigned long long)(uintptr_t)self,
                 (unsigned long long)(uintptr_t)ready,!IsWindowVisible(u.owner));
        if(UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),NULL,NULL)&&
           CreateProcessW(path,cmd,NULL,NULL,TRUE,EXTENDED_STARTUPINFO_PRESENT,NULL,u.stage,&si.StartupInfo,&pi)){
            HANDLE wait[]={ready,pi.hProcess};
            ok=WaitForMultipleObjects(2,wait,FALSE,8000)==WAIT_OBJECT_0;
            CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        }
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    free(si.lpAttributeList);CloseHandle(self);if(ready)CloseHandle(ready);
    return ok;
}
static void start_job(int package) {
    u.fetching=package;
    u.next=GetTickCount64()+RECHECK;
    wcscpy(u.status,package?L"Скачиваю и проверяю пакет…":L"Проверяю наличие новой версии…");
    u.thread=CreateThread(NULL,0,fetch_job,NULL,0,NULL);
    if(!u.thread){u.manual=u.approved=0;wcscpy(u.status,L"Не удалось начать проверку.");}
}
void rd_updates_init(HWND w){
    DWORD n=GetModuleFileNameW(NULL,u.exe,MAX_PATH);
    if(!n||n>=MAX_PATH||rd_profile_path(u.ini,L"settings.ini"))return;
    u.product=kind(u.exe);u.owner=w;
    u.mode=GetPrivateProfileIntW(L"updates",L"mode",RD_UPDATE_AUTO,u.ini);
    if(u.mode<0||u.mode>2)u.mode=RD_UPDATE_ASK;
    u.next=GetTickCount64()+7000;
    SetTimer(w,RD_UPDATE_TIMER,1000,NULL);
}
void rd_updates_controls(HWND dialog){
    CheckRadioButton(dialog,2070,2072,2070+u.mode);
    EnableWindow(GetDlgItem(dialog,2074),u.owner&&!u.thread);
    wchar_t text[380];
    swprintf(text,ARRAYSIZE(text),L"Версия %ls   ·   %ls",RD_VERSION_W,!u.owner?L"Откройте настройки в главном окне.":
        *u.status?u.status:u.product==2?L"Windows может запросить права администратора.":L"Обновления с GitHub");
    SetDlgItemTextW(dialog,2073,text);
    for(int i=2070;i<=2072;i++)EnableWindow(GetDlgItem(dialog,i),!!u.owner);
}
int rd_updates_save(HWND dialog,int manual){
    if(!u.owner)return 1;
    for(int i=0;i<=2;i++)if(IsDlgButtonChecked(dialog,2070+i)==BST_CHECKED&&u.mode!=i){
        wchar_t v[]={(wchar_t)(L'0'+i),0};
        if(!WritePrivateProfileStringW(L"updates",L"mode",v,u.ini)){
            MessageBoxW(dialog,L"Не удалось сохранить режим обновлений. Проверьте права на папку профиля.",
                        L"Обновления",MB_OK|MB_ICONWARNING);
            return 0;
        }
        u.mode=i;u.next=0;
        if(u.thread)InterlockedExchange(&u.discard,1);
        *u.status=0;
    }
    if(manual&&!u.thread){u.manual=1;u.next=0;}
    return 1;
}
static int other_windows(HWND w){
    HWND other=NULL;
    while((other=FindWindowExW(NULL,other,L"RemoteDesktopUI",NULL)))if(other!=w)return 1;
    return FindWindowW(L"RemoteDesktopHost",NULL)!=NULL;
}
void rd_updates_tick(HWND w,int idle) {
    if(!u.owner||u.owner!=w||!idle||!IsWindowEnabled(w)||rd_background_blocked())return;
    wchar_t installed[40],old[24]=L"pkg-";
    if(!u.thread&&GetPrivateProfileStringW(L"updates",L"old",L"",old+4,20,u.ini)==16&&wcsspn(old+4,L"0123456789abcdef")==16){
        wchar_t dir[MAX_PATH];
        if(!rd_profile_path(dir,old))clean(dir);
        WritePrivateProfileStringW(L"updates",L"old",NULL,u.ini);
    }
    if(GetPrivateProfileStringW(L"updates",L"receipt",L"",installed,ARRAYSIZE(installed),u.ini)&&
       !wcscmp(installed,RD_VERSION_W)){
        WritePrivateProfileStringW(L"updates",L"receipt",NULL,u.ini);
        const wchar_t *message=L"Установлена новая версия Remote Desktop " RD_VERSION_W L".";
        if(!IsWindowVisible(w)&&rd_background_receiving())rd_background_notice(message);
        else MessageBoxW(w,message,L"Обновление завершено",MB_OK|MB_ICONINFORMATION);
        return;
    }
    if(!u.thread){
        if(rd_update_due(u.mode,u.manual,1,GetTickCount64(),u.next))start_job(0);
        return;
    }
    if(WaitForSingleObject(u.thread,0)!=WAIT_OBJECT_0)return;
    if(!u.discard&&u.rc==1&&other_windows(w)){
        if(u.manual){u.discard=1;MessageBoxW(w,L"Сначала закройте другие окна Remote Desktop и повторите проверку.",L"Обновления",MB_ICONINFORMATION);}
        return;
    }
    CloseHandle(u.thread);u.thread=NULL;
    if(InterlockedExchange(&u.discard,0)){
        u.manual=u.approved=u.fetching=0;clean(u.stage);*u.stage=0;return;
    }
    if(u.rc<=0){
        wcscpy(u.status,!u.rc?L"Установлена актуальная версия.":u.fetching?
            L"Не удалось скачать или проверить пакет.":L"Не удалось проверить обновления. Проверьте соединение и подпись.");
        clean(u.stage);*u.stage=0;
        int show=u.manual||u.approved;
        u.manual=u.approved=0;
        if(show)MessageBoxW(w,u.status,L"Обновления",u.rc?MB_ICONWARNING:MB_ICONINFORMATION);
        return;
    }
    if(!u.fetching){
        u.approved=u.manual||u.mode!=RD_UPDATE_AUTO;
        if(u.approved){
            wchar_t prompt[300];
            swprintf(prompt,ARRAYSIZE(prompt),L"Доступна версия %hs (%.1f МБ).\n\nСкачать, установить и перезапустить Remote Desktop?",
                u.release.version,u.release.size/1048576.);
            u.manual=0;
            if(MessageBoxW(w,prompt,L"Обновление Remote Desktop",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES){
                wcscpy(u.status,L"Установка отложена.");u.approved=0;return;
            }
        }
        start_job(1);return;
    }
    if(!launch_worker()){
        clean(u.stage);*u.stage=0;
        wcscpy(u.status,L"Не удалось запустить установку.");
        if(u.approved)MessageBoxW(w,u.status,L"Обновление",MB_ICONWARNING);
        u.manual=u.approved=0;return;
    }
    KillTimer(w,RD_UPDATE_TIMER);
    rd_share_stop();
    DestroyWindow(w);
}

static int run_system(const wchar_t *exe,wchar_t *params,int elevate) {
    wchar_t system[MAX_PATH],path[MAX_PATH];
    if(!GetSystemDirectoryW(system,MAX_PATH)||!join(path,system,exe))return 0;
    SHELLEXECUTEINFOW spec={.cbSize=sizeof(spec),.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC,
        .lpVerb=elevate?L"runas":L"open",.lpFile=path,.lpParameters=params,.nShow=SW_HIDE};
    if(!ShellExecuteExW(&spec)||!spec.hProcess)return 0;
    DWORD rc=1;
    WaitForSingleObject(spec.hProcess,INFINITE);
    GetExitCodeProcess(spec.hProcess,&rc);CloseHandle(spec.hProcess);
    return rc==0||(rc==ERROR_SUCCESS_REBOOT_REQUIRED&&!_wcsicmp(exe,L"msiexec.exe"));
}
static int replace_zip(const wchar_t *bin,const wchar_t *stage,const wchar_t *package,const char *ver) {
    /* Only these application files belong to us. Config, downloads, logs and
       documents next to a portable install are deliberately left intact. */
    const wchar_t *names[]={L"rd-client.exe",L"rd-host.exe",L"rd-mcp.exe",L"rd-relay.exe",L"rd-service.exe"};
    struct item {wchar_t src[MAX_PATH],dest[MAX_PATH],tmp[MAX_PATH],backup[MAX_PATH];int exists;} items[5]={0};
    wchar_t params[1200],extract[MAX_PATH];
    if(wcslen(bin)>MAX_PATH-50||!join(extract,stage,L"bin")||!CreateDirectoryW(extract,NULL))return 0;
    swprintf(params,ARRAYSIZE(params),L"-xf \"%ls\" -C \"%ls\" --strip-components=2 \"Remote-Desktop-%hs-win64/bin/*.exe\"",package,extract,ver);
    int ok=run_system(L"tar.exe",params,0),moved=0;
    for(int i=0;i<5;i++){
        struct item *a=&items[i];
        if(!join(a->src,extract,names[i])||!join(a->dest,bin,names[i]))ok=0;
        if(!ok)continue;
        DWORD attr=GetFileAttributesW(a->dest);
        a->exists=attr!=INVALID_FILE_ATTRIBUTES;
        if((a->exists&&(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))||
            !GetTempFileNameW(bin,L"rdu",0,a->tmp)||!CopyFileW(a->src,a->tmp,FALSE)||
            (a->exists&&!GetTempFileNameW(bin,L"rdb",0,a->backup)))ok=0;
    }
    for(int i=0;i<5&&ok;i++){
        struct item *a=&items[i];
        if(a->exists)ok=ReplaceFileW(a->dest,a->tmp,a->backup,0,NULL,NULL);
        else ok=MoveFileExW(a->tmp,a->dest,MOVEFILE_WRITE_THROUGH);
        if(ok)moved++;
    }
    if(!ok)while(moved>0){
        struct item *a=&items[--moved];
        if(a->exists){
            if(!MoveFileExW(a->backup,a->dest,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))a->backup[0]=0;
        }else DeleteFileW(a->dest);
    }
    for(int i=0;i<5;i++){
        struct item *a=&items[i];
        if(*a->src)DeleteFileW(a->src);
        if(*a->backup)DeleteFileW(a->backup);
        if(*a->tmp)DeleteFileW(a->tmp);
    }
    RemoveDirectoryW(extract);
    return ok;
}
int rd_update_worker(void){
    int argc=0;
    wchar_t **argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv||argc!=5||wcscmp(argv[1],L"--finish-update"))return 1;
    HANDLE parent=(HANDLE)(uintptr_t)wcstoull(argv[2],NULL,10),ready=(HANDLE)(uintptr_t)wcstoull(argv[3],NULL,10);
    int tray=!wcscmp(argv[4],L"1");LocalFree(argv);
    wchar_t client[MAX_PATH],bin[MAX_PATH],path[MAX_PATH],stage[MAX_PATH],ini[MAX_PATH],expected[MAX_PATH];
    DWORD length=MAX_PATH;
    DWORD n=GetModuleFileNameW(NULL,stage,MAX_PATH);
    if(!n||n>=MAX_PATH||!under(stage)||rd_profile_path(expected,L"pkg-")||
       _wcsnicmp(expected,stage,wcslen(expected))||wcslen(stage)!=wcslen(expected)+16||
       wcsspn(stage+wcslen(expected),L"0123456789abcdef")!=16||
       !QueryFullProcessImageNameW(parent,0,client,&length)||rd_profile_path(ini,L"settings.ini"))return 1;
    wcscpy(bin,client);
    if(!under(bin)||_wcsicmp(client+wcslen(bin)+1,L"rd-client.exe")||!join(path,stage,STAGE_FILE))return 1;
    DWORD type=kind(client);
    FILE *metadata=_wfopen(path,L"rb");
    if(!metadata)return 1;
    char data[RD_MANIFEST_MAX+1];size_t bytes=fread(data,1,sizeof(data),metadata);
    fclose(metadata);
    rd_release release;
    if(rd_check_release(RD_VERSION,packages[type],data,bytes,&release)!=1||
       !join(path,stage,type?SETUP:ARCHIVE))return 1;
    FILE *locked=_wfsopen(path,L"rb",_SH_DENYWR);
    if(!locked||!rd_package_matches(&release,locked))return 1;
    if(!SetEvent(ready)||WaitForSingleObject(parent,60000)!=WAIT_OBJECT_0)return 1;
    CloseHandle(ready);CloseHandle(parent);
    int ok;
    if(type){
        wchar_t args[480];
        swprintf(args,ARRAYSIZE(args),L"/i \"%ls\" /quiet /norestart",path);
        ok=run_system(L"msiexec.exe",args,type==2);
    }else ok=replace_zip(bin,stage,path,release.version);
    fclose(locked);
    if(ok){
        wchar_t receipt[24];
        MultiByteToWideChar(CP_UTF8,0,release.version,-1,receipt,ARRAYSIZE(receipt));
        WritePrivateProfileStringW(L"updates",L"receipt",receipt,ini);
    }else MessageBoxW(NULL,L"Не удалось установить обновление. Проверьте права на папку и закройте другие окна приложения.",
                       L"Remote Desktop",MB_ICONWARNING);
    clean(stage);
    WritePrivateProfileStringW(L"updates",L"old",stage+wcslen(expected),ini);
    wchar_t cmd[340];
    swprintf(cmd,ARRAYSIZE(cmd),L"\"%ls\"%ls",client,tray?L" --tray":L"");
    STARTUPINFOW si={.cb=sizeof(si)};PROCESS_INFORMATION pi={0};
    if(CreateProcessW(client,cmd,NULL,NULL,FALSE,0,NULL,bin,&si,&pi)){
        CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    }
    return !ok;
}
