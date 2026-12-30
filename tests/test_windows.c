/* Use a private, non-interactive Win32 desktop and disposable application profiles.
 * The video tests link a synthetic surface. No user screen or input is needed. */
#include "rd_ui.h"
#include "../src/rd_window.h"
#include "rd_session.h"
#include "rd_identity.h"
#include "rd_access.h"
#include "rd_otp.h"
#include <time.h>
#include <bcrypt.h>
#include <stdio.h>

static wchar_t desktop_name[80];
static int previous_host,previous_viewer;
static PROCESS_INFORMATION server,client,relay,partner;
static int live;
static HWND panel,window;
#ifdef RD_TEST_PHONE_PEER
int phone_windows_login(HWND owner,unsigned port,const char *id,const char *password,int personal);
#endif

static int tab_error(int line){fprintf(stderr,"tab failed at %d, error %lu\n",line,GetLastError());return 0;}
static LPARAM screen_point(int x,int y){
    POINT pt={x,y};ClientToScreen(window,&pt);
    return MAKELPARAM(pt.x,pt.y);
}
static int frame_hit(int x,int y){
    return (int)SendMessageW(window,WM_NCHITTEST,0,screen_point(x,y));
}
static int frame_state(int zoom,int iconic){
    for(int i=0;i<100;i++){
        if(!!IsZoomed(window)==zoom&&!!IsIconic(window)==iconic)return 1;
        Sleep(25);
    }
    return 0;
}
static int caption_test(HWND page){
    RECT r,bounds,action;
    const int unit=rd_px(window,RD_CAPTION_WIDTH),y=rd_px(window,RD_TITLE_HEIGHT/2);
    GetClientRect(window,&r);GetWindowRect(window,&bounds);
    if(!IsZoomed(window)&&(r.right!=bounds.right-bounds.left||r.bottom!=bounds.bottom-bounds.top||
       frame_hit(1,1)!=HTTOPLEFT||frame_hit(r.right-2,r.bottom-2)!=HTBOTTOMRIGHT||
       frame_hit(1,y)!=HTLEFT||frame_hit(r.right-2,y)!=HTRIGHT))return tab_error(__LINE__);
    if(frame_hit(rd_px(window,34),y)!=HTSYSMENU||frame_hit(rd_px(window,115),y)!=HTCAPTION||
       frame_hit(rd_px(window,245),y)!=HTCLIENT||frame_hit(r.right/2,y*4)!=HTCLIENT)return tab_error(__LINE__);
    int hits[]={HTMINBUTTON,HTMAXBUTTON,HTCLOSE};
    for(int id=H_MINIMIZE;id<=H_CLOSE;id++){
        int x=r.right-(H_CLOSE-id)*unit-unit/2;
        HWND button=GetDlgItem(page,id);
        if(!IsWindowVisible(button)||!GetWindowTextLengthW(button)||frame_hit(x,y)!=hits[id-H_MINIMIZE])return tab_error(__LINE__);
        GetWindowRect(button,&action);MapWindowPoints(NULL,window,(POINT*)&action,2);
        if(!PtInRect(&action,(POINT){x,y}))return tab_error(__LINE__);
    }
    int x=r.right-unit/2;
    HWND close=GetDlgItem(page,H_CLOSE);
    SendMessageW(window,WM_NCLBUTTONDOWN,HTCLOSE,screen_point(x,y));
    if((INT_PTR)GetPropW(close,L"RD.CaptionState")!=2)return tab_error(__LINE__);
    SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,y*4));
    if(GetPropW(close,L"RD.CaptionState"))return tab_error(__LINE__);
    SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(x,y*4));
    if(GetPropW(close,L"RD.CaptionState")||!IsWindow(page))return tab_error(__LINE__);
    if(page!=window)return 1;
    if(!IsZoomed(window)){
        x-=unit;
        SendMessageW(window,WM_NCLBUTTONDOWN,HTMAXBUTTON,screen_point(x,y));
        SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(x,y));
        if(!frame_state(1,0))return tab_error(__LINE__);
        MONITORINFO mon={.cbSize=sizeof(mon)};
        if(!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&mon))return tab_error(__LINE__);
        GetClientRect(window,&r);MapWindowPoints(window,NULL,(POINT*)&r,2);
        if(!EqualRect(&r,&mon.rcWork))return tab_error(__LINE__);
        SendMessageW(window,WM_NCLBUTTONDBLCLK,HTCAPTION,screen_point(rd_px(window,115),y));
        if(!frame_state(0,0))return tab_error(__LINE__);
        SendDlgItemMessageW(window,H_MINIMIZE,BM_CLICK,0,0);
        if(!frame_state(0,1))return tab_error(__LINE__);
        SendMessageW(window,WM_SYSCOMMAND,SC_RESTORE,0);
        if(!frame_state(0,0))return tab_error(__LINE__);
    }
    puts("Integrated caption, resizing, hit regions, cancel, maximize and restore passed");
    return 1;
}
static int tabs_switch(void){
    HWND tab=NULL;
    PostMessageW(window,WM_COMMAND,H_NEW,0);
    for(int i=0;i<140;i++){
        tab=FindWindowExW(window,NULL,L"RemoteDesktopUI",NULL);
        if(tab&&GetPropW(tab,L"RD.TabRank")&&IsWindowVisible(tab))break;
        Sleep(40);
    }
    if(!tab||!IsWindowVisible(tab)||GetParent(tab)!=window||!GetDlgItem(tab,H_ADDRESS))return tab_error(__LINE__);
    if(!caption_test(tab))return 0;
    HWND control=GetDlgItem(tab,H_ADDRESS);
    if(!SendMessageW(control,WM_SETTEXT,0,(LPARAM)L"123 456 789"))return 0;
    PostMessageW(window,RD_TAB_SWITCH,(WPARAM)window,0);
    for(int i=0;i<80&&IsWindowVisible(tab);i++)Sleep(25);
    if(IsWindowVisible(tab))return tab_error(__LINE__);
    PostMessageW(window,RD_TAB_SWITCH,(WPARAM)tab,0);
    for(int i=0;i<80&&!IsWindowVisible(tab);i++)Sleep(25);
    if(!IsWindowVisible(tab)||!GetWindowTextLengthW(tab))return tab_error(__LINE__);
    wchar_t entry[32]={0};
    SendMessageW(control,WM_GETTEXT,32,(LPARAM)entry);
    if(wcscmp(entry,L"123 456 789"))return tab_error(__LINE__);
    if(!SendDlgItemMessageW(window,H_ADDRESS,WM_SETTEXT,0,(LPARAM)L"321 654 987"))return tab_error(__LINE__);
    PostMessageW(tab,WM_COMMAND,H_ADD,0);
    PostMessageW(window,WM_COMMAND,H_ADD,0);
    HWND second=GetDlgItem(tab,H_ITEM+1);
    for(int i=0;i<120&&!IsWindowVisible(second);i++)Sleep(25);
    if(!IsWindowVisible(second))return tab_error(__LINE__);
    puts("Concurrent additions in two native tabs synchronized");
    PostMessageW(tab,WM_CLOSE,0,0);
    for(int i=0;i<100&&IsWindow(tab);i++)Sleep(30);
    if(IsWindow(tab)||!IsWindowVisible(window))return tab_error(__LINE__);
    SendMessageW(window,WM_COMMAND,H_RECENT,0);
    SendDlgItemMessageW(window,H_ADDRESS,WM_SETTEXT,0,(LPARAM)L"");
    puts("Native child tab focus, state and close passed");
    return 1;
}

static HWND prompt_for(DWORD pid, HWND exclude) {
    for (int i=0;i<100;++i) {
        HWND h=NULL;
        while ((h=FindWindowExW(NULL,h,L"#32770",NULL))) {
            DWORD owner;
            GetWindowThreadProcessId(h,&owner);
            if (owner==pid && h!=exclude && IsWindowVisible(h)) return h;
        }
        Sleep(40);
    }
    return NULL;
}

static BOOL CALLBACK find_edit(HWND child,LPARAM ctx) {
    wchar_t cls[64];
    GetClassNameW(child,cls,64);
    if (IsWindowVisible(child) && !_wcsicmp(cls,L"Edit")) {
        *(HWND *)ctx=child;
        return FALSE;
    }
    return TRUE;
}

static int dialog_file(HWND dlg,const wchar_t *path) {
    if (!dlg) return 0;
    HWND edit=NULL;
    for (int i=0;i<30 && !edit;i++) {
        Sleep(40);
        EnumChildWindows(dlg,find_edit,(LPARAM)&edit);
    }
    if (!edit || !SendMessageW(edit,WM_SETTEXT,0,(LPARAM)path)) return 0;
    PostMessageW(dlg,WM_COMMAND,IDOK,0);
    return 1;
}

static int file_round_trip(int mode) {
    int printing=mode==1,from_host=mode!=0;
    wchar_t dir[MAX_PATH],src[MAX_PATH],dst[MAX_PATH];
    DWORD len=GetTempPathW(MAX_PATH,dir);
    if (!len || len>=MAX_PATH-50) return 0;
    swprintf(src,MAX_PATH,L"%lsrd-%lu-%llu-in.%ls",dir,GetCurrentProcessId(),GetTickCount64(),printing?L"pdf":L"bin");
    swprintf(dst,MAX_PATH,L"%lsrd-%lu-%llu-out.%ls",dir,GetCurrentProcessId(),GetTickCount64(),printing?L"pdf":L"bin");
    if (GetFileAttributesW(dst)!=INVALID_FILE_ATTRIBUTES) return 0;
    HANDLE f=CreateFileW(src,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return 0;
    unsigned char data[65536],actual[65536];
    DWORD n;
    for (size_t j=0;j<sizeof(data);++j) data[j]=(unsigned char)(j*31);
    int chunks=printing?1:live?4:145;
    for (int i=0;i<chunks;++i) {
        if(printing)memcpy(data,"%PDF-1.7",8);else data[0]=(unsigned char)i;
        if (!WriteFile(f,data,sizeof(data),&n,NULL) || n!=sizeof(data)) { CloseHandle(f); return 0; }
    }
    CloseHandle(f);
    PostMessageW(from_host?panel:window,WM_COMMAND,printing?1125:from_host?1113:RD_UI_BTN_OFFER,0);
    if (!dialog_file(from_host?prompt_for(server.dwProcessId,panel):prompt_for(client.dwProcessId,NULL),src)) {
        fprintf(stderr,"File picker missing\n"); DeleteFileW(src); return 0;
    }
    if(mode==2){
        HWND accept=GetDlgItem(window,4404);
        for(int i=0;i<100&&!IsWindowEnabled(accept);i++)Sleep(40);
        if(!IsWindowEnabled(accept)||!IsWindowVisible(accept)||GetFileAttributesW(dst)!=INVALID_FILE_ATTRIBUTES){
            DeleteFileW(src);return 0;
        }
        PostMessageW(window,WM_COMMAND,4404,0);
    }
    if (!dialog_file(from_host?prompt_for(client.dwProcessId,NULL):prompt_for(server.dwProcessId,panel),dst)) {
        fprintf(stderr,"Save dialog missing\n"); DeleteFileW(src); return 0;
    }
    /* A completed transfer is renamed through its exclusive file handle.
       The final name can be visible just before the receiver closes it. */
    DWORD open_error=ERROR_FILE_NOT_FOUND;
    for (int i=0;i<400;++i) {
        f=CreateFileW(dst,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if (f!=INVALID_HANDLE_VALUE) break;
        open_error=GetLastError();
        if (open_error!=ERROR_FILE_NOT_FOUND && open_error!=ERROR_SHARING_VIOLATION) break;
        if (i%60==59) {
            char msg[512];
            wchar_t status[256]={0};
            SendDlgItemMessageW(panel,1108,WM_GETTEXT,256,(LPARAM)status);
            WideCharToMultiByte(CP_UTF8,0,status,-1,msg,sizeof(msg),NULL,NULL);
            fprintf(stderr,"Transfer progress: %s\n",msg);
        }
        Sleep(50);
    }
    if (f==INVALID_HANDLE_VALUE) {
        fprintf(stderr,"Cannot open delivered file (Windows error %lu)\n",open_error);
        DeleteFileW(src);
        return 0;
    }
    int ok=1;
    if(printing) {
        HWND choice=prompt_for(client.dwProcessId,NULL);
        if(!choice||!GetDlgItem(choice,IDNO))ok=0;
        else {
            PostMessageW(choice,WM_COMMAND,IDNO,0);
            for(int i=0;i<100 && IsWindow(choice);i++)Sleep(20);
            if(IsWindow(choice)||!IsWindowEnabled(window))ok=0;
        }
    }
    for (int i=0;i<chunks;++i) {
        if(!printing)data[0]=(unsigned char)i;
        if (!ReadFile(f,actual,sizeof(actual),&n,NULL) || n!=sizeof(data) || memcmp(data,actual,n)) ok=0;
    }
    if (!ReadFile(f,actual,1,&n,NULL) || n) ok=0;
    CloseHandle(f);
    if (ok) DeleteFileW(dst);
    DeleteFileW(src);
    return ok;
}

/* Exercise stdio and the actual local bridge. Discard all image bytes. */
enum agent_mode { LEGACY_MCP, MODERN_MCP, JSON_CLI };
static int agent_request(enum agent_mode mode,const char *tool,const char *expected,int deny) {
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    HANDLE in,write_end,out,read_end;
    if (!CreatePipe(&in,&write_end,&sa,0) || !CreatePipe(&read_end,&out,&sa,0)) return 0;
    SetHandleInformation(write_end,HANDLE_FLAG_INHERIT,0);
    SetHandleInformation(read_end,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW si={.cb=sizeof(si),.lpDesktop=desktop_name,.dwFlags=STARTF_USESTDHANDLES,.hStdInput=in,
                     .hStdOutput=out,.hStdError=out};
    PROCESS_INFORMATION process={0};
    wchar_t cmd[48];
    wcscpy(cmd,mode==JSON_CLI?L".\\rd-mcp.exe --call":L".\\rd-mcp.exe");
    if (!CreateProcessW(NULL,cmd,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&process)) return 0;
    CloseHandle(in);
    CloseHandle(out);
    char rpc[1024];
    const char *args=!strcmp(tool,"wait_for_window")?"{\"title\":\"RD-test-absent-window-5577\",\"timeout_ms\":180}":
                     !strcmp(tool,"select_monitor")?"{\"monitor\":2}":deny?"{\"x\":10,\"y\":10}":"{}";
    int n;
    if(mode==JSON_CLI)n=snprintf(rpc,sizeof(rpc),"{\"name\":\"%s\",\"arguments\":%s}\n",tool,args);
    else if(mode==MODERN_MCP)n=snprintf(rpc,sizeof(rpc),
        "{\"jsonrpc\":\"2.0\",\"id\":\"test-42\",\"method\":\"tools/call\",\"params\":{"
        "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\","
        "\"io.modelcontextprotocol/clientCapabilities\":{}},\"name\":\"%s\",\"arguments\":%s}}\n",tool,args);
    else n=snprintf(rpc,sizeof(rpc),
        "{\"id\":\"one\",\"jsonrpc\":\"2.0\",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":%s}}\n",
        tool,args);
    DWORD count=0;
    WriteFile(write_end,rpc,n,&count,NULL);
    CloseHandle(write_end);
    int prompted=0;
    if (deny) {
        HWND dialog=prompt_for(server.dwProcessId,panel);
        if (dialog) {
            prompted=1;
            if (deny==2) {
                SendMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
                PostMessageW(dialog,TDM_CLICK_BUTTON,IDYES,0);
            } else PostMessageW(dialog,TDM_CLICK_BUTTON,deny==3?IDYES:IDNO,0);
        }
    }
    char prefix[768]={0},block[16384];
    unsigned copied=0;
    ULONGLONG start=GetTickCount64();
    while (GetTickCount64()-start<5500) {
        DWORD available;
        if (!PeekNamedPipe(read_end,NULL,0,NULL,&available,NULL)) break;
        if (!available) { Sleep(4); continue; }
        if (!ReadFile(read_end,block,sizeof(block),&count,NULL) || !count) break;
        DWORD use=min(sizeof(prefix)-copied-1,count);
        memcpy(prefix+copied,block,use);
        copied+=use;
    }
    if (WaitForSingleObject(process.hProcess,500)==WAIT_TIMEOUT) TerminateProcess(process.hProcess,1);
    CloseHandle(read_end);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (deny && (!prompted || !strstr(prefix,expected)))
        fprintf(stderr,"Prompt shown: %d. Received reply: %d bytes.\n",prompted,copied);
    return (!deny || prompted) && strstr(prefix,expected)!=NULL &&
        (mode!=MODERN_MCP || (strstr(prefix,"\"resultType\":\"complete\"") && strstr(prefix,"test-42"))) &&
        (mode!=JSON_CLI || (!strstr(prefix,"jsonrpc")&&strstr(prefix,"\"content\"")));
}
static int mcp(const char *tool,const char *expected,int deny) {
    return agent_request(LEGACY_MCP,tool,expected,deny);
}
static int agent_settings(void) {
    SendMessageW(window,WM_COMMAND,RD_UI_BTN_SETTINGS,0);
    HWND tab=GetDlgItem(window,RD_SETTINGS_TAB),settings=GetDlgItem(tab,RD_SETTINGS_BODY);
    if(!tab||!settings||!IsWindowVisible(tab)||IsWindowVisible(GetDlgItem(window,H_ADDRESS)))return 0;
    if(!PostMessageW(GetDlgItem(tab,2050),WM_KEYDOWN,VK_DOWN,0))return 0;
    for(int i=0;i<80&&!IsWindowVisible(GetDlgItem(settings,2160));i++)Sleep(25);
    if(!IsWindowVisible(GetDlgItem(settings,2160)))return 0;
    for(int i=0;i<4;i++)PostMessageW(GetDlgItem(tab,2051),WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA/4),0);
    for(int i=0;i<80&&!GetScrollPos(settings,SB_VERT);i++)Sleep(25);
    if(GetScrollPos(settings,SB_VERT)<=0)return 0;
    if(!PostMessageW(GetDlgItem(tab,2051),WM_KEYDOWN,VK_PRIOR,0))return 0;
    for(int i=0;i<80&&GetScrollPos(settings,SB_VERT)>0;i++)Sleep(25);
    if(GetScrollPos(settings,SB_VERT)>0)return 0;
    const int pages[]={2050,2051,2100,2052,2053,2057,2054,2055,2101,2102,2056,2058,2103,2104};
    const int first[]={1003,2025,2140,2001,1004,2061,2034,2031,2155,2156,2024,2070,2165,2167};
    for(unsigned page=0;page<ARRAYSIZE(pages);page++){
        if(!IsWindowVisible(GetDlgItem(tab,pages[page])))return 0;
        SendDlgItemMessageW(tab,pages[page],BM_CLICK,0,0);
        for(unsigned i=0;i<ARRAYSIZE(first);i++)
            if(!!IsWindowVisible(GetDlgItem(settings,first[i]))!=(i==page))return 0;
    }
    SendMessageW(tab,WM_COMMAND,2050,0);
    const UINT compact=IsDlgButtonChecked(settings,2036);
    SendDlgItemMessageW(settings,2036,BM_CLICK,0,0);
    SendMessageW(window,WM_COMMAND,RD_UI_BTN_SETTINGS,0);
    if(IsWindowVisible(tab)||!IsWindowVisible(GetDlgItem(window,H_ADDRESS)))return 0;
    SendMessageW(window,WM_COMMAND,RD_UI_BTN_SETTINGS,0);
    if(!IsWindowVisible(tab)||IsDlgButtonChecked(settings,2036)==compact)return 0;
    puts("14 settings pages and a draft survived switching between settings and the connection");
    PostMessageW(settings,WM_COMMAND,2090,0);
    HWND profile=prompt_for(client.dwProcessId,settings);
    if(!profile||!GetDlgItem(profile,2101)||!GetDlgItem(profile,2111))return 0;
    if(!(GetWindowLongPtrW(GetDlgItem(profile,2103),GWL_STYLE)&ES_PASSWORD))return 0;
    SendDlgItemMessageW(profile,2101,WM_SETTEXT,0,(LPARAM)L"http://example.invalid/");
    SendDlgItemMessageW(profile,2102,WM_SETTEXT,0,(LPARAM)L"test");
    SendDlgItemMessageW(profile,2103,WM_SETTEXT,0,(LPARAM)L"not-accepted");
    SendMessageW(profile,WM_COMMAND,2106,0);
    if(GetWindowTextLengthW(GetDlgItem(profile,2103))||!IsWindowEnabled(GetDlgItem(profile,2106)))return 0;
    SendMessageW(profile,WM_COMMAND,IDCANCEL,0);
    SendMessageW(tab,WM_COMMAND,2051,0);
    PostMessageW(settings,WM_COMMAND,2092,0);
    HWND events=prompt_for(client.dwProcessId,settings);
    if(!events||!GetDlgItem(events,2223)||!IsDlgButtonChecked(events,2225))return 0;
    for(unsigned pass=0;pass<2;pass++){
        SendDlgItemMessageW(events,2225,BM_CLICK,0,0);
        SendMessageW(events,WM_COMMAND,IDOK,0);
        PostMessageW(settings,WM_COMMAND,2092,0);
        events=prompt_for(client.dwProcessId,settings);
        if(!events||IsDlgButtonChecked(events,2225)!=pass)return 0;
    }
    SendMessageW(events,WM_COMMAND,IDCANCEL,0);
    PostMessageW(settings,WM_COMMAND,2091,0);
    HWND devices=prompt_for(client.dwProcessId,settings);
    if(!devices||!GetDlgItem(devices,2201)||IsWindowEnabled(GetDlgItem(devices,2203)))return 0;
    SendDlgItemMessageW(devices,2201,BM_CLICK,0,0);
    if(!IsDlgButtonChecked(devices,2201)||GetWindowTextLengthW(GetDlgItem(devices,2202))<39)return 0;
    SendMessageW(devices,WM_COMMAND,IDOK,0);
    SendMessageW(tab,WM_COMMAND,2056,0);
    PostMessageW(settings,WM_COMMAND,2024,0);
    HWND options=prompt_for(client.dwProcessId,settings);
    if(!options||!GetDlgItem(options,1801))return 0;
    int n=(int)SendDlgItemMessageW(options,1801,CB_GETCOUNT,0,0);
    if(n<9)return 0;
    for(int i=0;i<n;++i) {
        wchar_t config[1200]={0};
        SendDlgItemMessageW(options,1801,CB_SETCURSEL,i,0);
        SendMessageW(options,WM_COMMAND,MAKEWPARAM(1801,CBN_SELCHANGE),0);
        SendDlgItemMessageW(options,1803,WM_GETTEXT,ARRAYSIZE(config),(LPARAM)config);
        if(!wcsstr(config,L"rd-mcp.exe")||!IsWindowEnabled(GetDlgItem(options,IDOK)))return 0;
    }
    SendMessageW(options,WM_COMMAND,IDCANCEL,0);
    SendMessageW(tab,WM_COMMAND,IDCANCEL,0);
    if(IsWindow(tab)||!IsWindowVisible(GetDlgItem(window,H_ADDRESS)))return 0;
    for(int i=0;i<100 && !IsWindowEnabled(window);i++)Sleep(20);
    return IsWindowEnabled(window);
}
static int launch(PROCESS_INFORMATION *p, wchar_t *cmd) {
    STARTUPINFOW si={.cb=sizeof(si),.lpDesktop=desktop_name};
    return CreateProcessW(NULL,cmd,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,p);
}
static HWND find_window(DWORD pid,const wchar_t *cls) {
    for (int i=0;i<120;++i) {
        HWND current=NULL;
        while ((current=FindWindowExW(NULL,current,cls,NULL))) {
            DWORD owner;
            GetWindowThreadProcessId(current,&owner);
            if (owner==pid && IsWindowVisible(current)) return current;
        }
        Sleep(40);
    }
    return NULL;
}
static int wait_flag(HWND h,int id,int expected) {
    wchar_t last[256]={0};
    for (int i=0;i<(live?500:140);++i) {
        HWND child=GetDlgItem(h,id);
        if (child && !!IsWindowEnabled(child)==expected &&
            (h!=window || !expected || IsWindowVisible(child)))return 1;
        if(h==panel) {
            wchar_t status[256]={0};
            SendDlgItemMessageW(panel,1108,WM_GETTEXT,256,(LPARAM)status);
            if(wcscmp(last,status)) {
                char s[768]={0};
                WideCharToMultiByte(CP_UTF8,0,status,-1,s,sizeof(s),NULL,NULL);
                fprintf(stderr,"Host waiting on %d: %s\n",id,s);
                wcscpy(last,status);
            }
        }
        Sleep(40);
    }
    return 0;
}
static int frame(int expected) {
    for (int i=0;i<150;++i) {
        if (!!SendMessageW(window,RD_UI_FRAME_READY,0,0)==expected) return 1;
        if(i==2 || i==22 || i==110) {
            wchar_t status[256]={0};
            char s[768]={0};
            SendDlgItemMessageW(panel,1108,WM_GETTEXT,256,(LPARAM)status);
            WideCharToMultiByte(CP_UTF8,0,status,-1,s,sizeof(s),NULL,NULL);
            fprintf(stderr,"Frame wait, video visible %d, status %s\n",IsWindowVisible(GetDlgItem(window,1090)),s);
        }
        Sleep(40);
    }
    return 0;
}
/* A local viewer may disable text exchange during a session. This must not
 * grant a new host permission or interrupt video and file transfers. */
static int session_settings(void){
    for(int pass=0;pass<2;pass++){
        if(!wait_flag(window,RD_UI_BTN_CLIPBOARD,pass==0))return 0;
        SendMessageW(window,WM_COMMAND,RD_UI_BTN_SETTINGS,0);
        HWND tab=GetDlgItem(window,RD_SETTINGS_TAB),body=GetDlgItem(tab,RD_SETTINGS_BODY);
        if(!IsWindowVisible(body)||IsWindowVisible(GetDlgItem(window,1090)))return 0;
        SendMessageW(tab,WM_COMMAND,2051,0);
        if(!IsWindowVisible(GetDlgItem(body,2160))||IsWindowEnabled(GetDlgItem(body,2160))||
           IsWindowEnabled(GetDlgItem(body,2025)))return 0;
        SendMessageW(tab,WM_COMMAND,2054,0);
        if(!!IsDlgButtonChecked(body,2147)!=(pass==0))return 0;
        SendDlgItemMessageW(body,2147,BM_CLICK,0,0);
        if(!!IsDlgButtonChecked(body,2147)!=(pass!=0))return 0;
        SendMessageW(tab,WM_COMMAND,IDOK,0);
        if(IsWindow(tab)||!IsWindowVisible(GetDlgItem(window,1090))||
           !wait_flag(window,RD_UI_BTN_CLIPBOARD,pass!=0)||
           !wait_flag(window,RD_UI_BTN_FILE_XFER,1)||!frame(1))return 0;
    }
    puts("Session settings kept incoming policy locked, updated clipboard and restored video");
    return 1;
}
static int wait_screen(int index,int width) {
    for(int i=0;i<180;i++) {
        wchar_t label[8]={0};
        SendDlgItemMessageW(window,RD_UI_BTN_DISPLAY,WM_GETTEXT,8,(LPARAM)label);
        if(_wtoi(label)==index+1 && SendMessageW(window,RD_UI_FRAME_WIDTH,0,0)==width &&
            IsWindowEnabled(GetDlgItem(window,RD_UI_BTN_DISPLAY)))return 1;
        Sleep(40);
    }
    return 0;
}
static int select_screen(int index,int width) {
    PostMessageW(window,WM_COMMAND,RD_UI_DISPLAY_BASE+index,0);
    return wait_screen(index,width);
}
static int enable_agents(void) {
    if(!IsDlgButtonChecked(panel,1107))SendDlgItemMessageW(panel,1107,BM_CLICK,0,0);
    Sleep(250);
    PostMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
    HWND allow=prompt_for(client.dwProcessId,NULL);
    if(!allow)return 0;
    PostMessageW(allow,WM_COMMAND,IDYES,0);
    Sleep(400);
    return mcp("session_status","Connected.",0);
}
static int choose_agent_window(HWND test) {
    PostMessageW(panel,WM_COMMAND,1137,0);
    HWND picker=prompt_for(server.dwProcessId,panel);
    if(!picker||!GetDlgItem(picker,2231))return 0;
    int count=(int)SendDlgItemMessageW(picker,2231,CB_GETCOUNT,0,0);
    int index=0;
    for(int i=1;i<count;i++){
        if((HWND)SendDlgItemMessageW(picker,2231,CB_GETITEMDATA,i,0)==test)index=i;
    }
    if(!index&&test){PostMessageW(picker,WM_COMMAND,IDCANCEL,0);return 0;}
    SendDlgItemMessageW(picker,2231,CB_SETCURSEL,index,0);
    PostMessageW(picker,WM_COMMAND,IDOK,0);
    for(int i=0;i<60&&IsWindow(picker);i++)Sleep(40);
    return !IsWindow(picker)&&!IsDlgButtonChecked(panel,1107);
}
/* File and print prompts can still be closing when chat is requested.
 * Never confuse a different modal dialog in the same process with chat. */
static HWND wait_chat(DWORD pid){
    ULONGLONG until=GetTickCount64()+6000;
    do{
        HWND w=NULL;
        while((w=FindWindowExW(NULL,w,L"#32770",NULL))){
            DWORD owner=0;
            GetWindowThreadProcessId(w,&owner);
            if(owner==pid&&IsWindowVisible(w)&&GetDlgItem(w,1401)&&
               IsWindowEnabled(GetDlgItem(w,1402)))return w;
        }
        Sleep(25);
    }while(GetTickCount64()<until);
    return NULL;
}
static int chat_round_trip(void) {
    if(!PostMessageW(window,WM_COMMAND,RD_UI_BTN_CHAT,0))return 0;
    HWND chat=wait_chat(client.dwProcessId);
    if(!chat){fprintf(stderr,"Chat did not open on viewer\n");return 0;}
    if(!SendDlgItemMessageW(chat,1402,WM_SETTEXT,0,(LPARAM)L"client-to-host"))return 0;
    SendMessageW(chat,WM_COMMAND,IDOK,0);
    if(GetWindowTextLengthW(GetDlgItem(chat,1402))){fprintf(stderr,"Viewer could not send chat\n");return 0;}
    HWND host_chat=GetDlgItem(panel,1126);
    if(!host_chat)host_chat=wait_chat(server.dwProcessId);
    if(!host_chat||!GetDlgItem(host_chat,1401)){fprintf(stderr,"Host chat was absent\n");return 0;}
    wchar_t text[512]={0};
    for(int i=0;i<150;i++){
        SendDlgItemMessageW(host_chat,1401,WM_GETTEXT,512,(LPARAM)text);
        if(wcsstr(text,L"client-to-host"))break;
        Sleep(40);
    }
    if(!wcsstr(text,L"client-to-host")){fprintf(stderr,"Message missing on host\n");return 0;}
    if(!SendDlgItemMessageW(host_chat,1402,WM_SETTEXT,0,(LPARAM)L"host-to-client"))return 0;
    SendMessageW(host_chat,WM_COMMAND,IDOK,0);
    if(GetWindowTextLengthW(GetDlgItem(host_chat,1402))){fprintf(stderr,"Host could not send chat\n");return 0;}
    for(int i=0;i<150;i++){
        SendDlgItemMessageW(chat,1401,WM_GETTEXT,512,(LPARAM)text);
        if(wcsstr(text,L"host-to-client") && wcsstr(text,L"client-to-host")) {
            PostMessageW(chat,WM_CLOSE,0,0);
            PostMessageW(host_chat,WM_CLOSE,0,0);
            return 1;
        }
        Sleep(40);
    }
    fprintf(stderr,"Reply missing on viewer\n");
    return 0;
}
static void close_child(PROCESS_INFORMATION *p,HWND h) {
    if (!p->hProcess) return;
    if (h) PostMessageW(h,WM_CLOSE,0,0);
    if (WaitForSingleObject(p->hProcess,2000)==WAIT_TIMEOUT) TerminateProcess(p->hProcess,1);
    CloseHandle(p->hThread);
    CloseHandle(p->hProcess);
}
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
static int make_profile(wchar_t *path,wchar_t role) {
    wchar_t tmp[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,tmp);
    if(!n || n>=MAX_PATH-72)return 0;
    swprintf(path,MAX_PATH,L"%lsrd-%lu-%llu-%lc",tmp,GetCurrentProcessId(),GetTickCount64(),role);
    if(!CreateDirectoryW(path,NULL)) { path[0]=0;return 0; }
    return 1;
}
static int use_profile(const wchar_t *path,int relay_port) {
    rd_network net={0};
    if(relay_port) {
        strcpy(net.relay,"127.0.0.1");
        net.port=(uint16_t)relay_port;
    }
    return SetEnvironmentVariableW(L"APPDATA",path)&&SetEnvironmentVariableW(L"LOCALAPPDATA",path)
        && !rd_network_save(live?NULL:&net);
}
/* Install the same portable client settings on both test endpoints. The
 * current directory stays unchanged so only EXE-relative lookup works. */
static int use_package(const wchar_t *path,unsigned port,int previous) {
    wchar_t file[MAX_PATH],address[64];
    if(!use_profile(path,0)||rd_network_save(NULL))return 0;
    swprintf(file,MAX_PATH,L"%ls\\rd-client.exe",path);
    if(!CopyFileW(previous?L".\\previous\\rd-client.exe":L".\\rd-client.exe",file,TRUE))return 0;
    swprintf(file,MAX_PATH,L"%ls\\rd-server.ini",path);
    swprintf(address,64,L"127.0.0.1:%u",port);
    return WritePrivateProfileStringW(L"connection",L"relay",address,file);
}
static void remove_profile(const wchar_t *path) {
    if(!*path)return;
    const wchar_t *files[]={L"device.id",L"settings.ini",L"network.ini",L"connections.dat",L"catalog.json",L"webdav.dat",L"events.dat",L"viewer.key",L"devices.dat",L"otp.key",L"access.dat",L"connection.ini"};
    wchar_t name[MAX_PATH];
    for(size_t i=0;i<ARRAYSIZE(files);i++) {
        swprintf(name,MAX_PATH,L"%ls\\RemoteDesktop\\%ls",path,files[i]);
        DeleteFileW(name);
    }
    swprintf(name,MAX_PATH,L"%ls\\RemoteDesktop",path);
    RemoveDirectoryW(name);
    swprintf(name,MAX_PATH,L"%ls\\rd-client.exe",path);
    DeleteFileW(name);
    swprintf(name,MAX_PATH,L"%ls\\rd-server.ini",path);
    DeleteFileW(name);
    RemoveDirectoryW(path);
}
static int issued(char *pass,const char *previous) {
    for(int i=0;i<(live?500:180);i++) {
        Sleep(40);
        if(SendDlgItemMessageA(panel,1104,WM_GETTEXT,64,(LPARAM)pass)==19 &&
           rd_password_valid(pass) && strcmp(pass,previous))return 1;
    }
    return 0;
}
static int check_book(const wchar_t *base,const char *id,const char *password) {
    wchar_t file[MAX_PATH];
    swprintf(file,MAX_PATH,L"%ls\\RemoteDesktop\\connections.dat",base);
    FILE *f=_wfopen(file,L"rb");
    if(!f)return 0;
    char row[1024]={0};
    unsigned entries=0,mask=0;
    while(fgets(row,sizeof(row),f)){
        if(row[9]!='\t'||strstr(row,password)||strstr(row,"127.0.0.1")){fclose(f);return 0;}
        if(!entries&&strncmp(row,id,9)){fclose(f);return 0;}
        if(!strncmp(row,id,9))mask|=1;
        if(!strncmp(row,"123456789\t",10))mask|=2;
        if(!strncmp(row,"321654987\t",10))mask|=4;
        entries++;
    }
    fclose(f);
    return entries==3&&mask==7;
}
int main(int argc,char **argv) {
    /* Explicit opt-in runs synthetic video and file-only sessions.
       CTest always uses loopback. No input or agent requests in live mode. */
    live=argc==2 && !strcmp(argv[1],"--internet");
    previous_host=argc==2&&!strcmp(argv[1],"--previous-host");
    previous_viewer=argc==2&&!strcmp(argv[1],"--previous-viewer");
    if(argc>1&&!live&&!previous_host&&!previous_viewer)return 2;
    if(live) {
        rd_network defaults;
        if(rd_network_default(&defaults) || !*defaults.relay)return 2;
    }
    HWND main_host=NULL;
    int result=1;
    unsigned port=30000+(GetCurrentProcessId()%25000);
    wchar_t cmd[MAX_PATH+80],host_path[MAX_PATH]={0},client_path[MAX_PATH]={0};
    char code[64]={0},previous[64]={0},id[10]={0},actual[10]={0};
    swprintf(desktop_name,80,L"RDTest%lu%llu",GetCurrentProcessId(),GetTickCount64());
    HDESK desktop=CreateDesktopW(desktop_name,NULL,NULL,0,GENERIC_ALL,NULL);
    CHECK(desktop && SetThreadDesktop(desktop));
    CHECK(make_profile(host_path,L'H') && make_profile(client_path,L'C'));
    CHECK(!rd_transport_init());
    unsigned char seed[20];
    char totp[7];
    for (int run=live?1:0;run<4;run+=live?2:1) {
        if(run>0) {
            close_child(&server,panel);
            server=(PROCESS_INFORMATION){0};
            panel=NULL;
        }
        if(run==2) {
            ++port;
            swprintf(cmd,128,L".\\rd-relay.exe --loopback --port %u --peer 127.0.0.1:%u",port,port+1);
            CHECK(launch(&relay,cmd));
            swprintf(cmd,128,L".\\rd-relay.exe --loopback --port %u --peer 127.0.0.1:%u",port+1,port);
            CHECK(launch(&partner,cmd));
            Sleep(350);
        }
        {
            CHECK(run==3&&!live?use_package(host_path,port,previous_host):use_profile(host_path,run==2?port:0));
            if(run==3) {
                if(!live){
                    wchar_t prior_otp[MAX_PATH];
                    CHECK(!rd_profile_path(prior_otp,L"otp.key")&&DeleteFileW(prior_otp));
                }
                CHECK(!BCryptGenRandom(NULL,seed,sizeof(seed),BCRYPT_USE_SYSTEM_PREFERRED_RNG));
                CHECK(!rd_otp_value(seed,(uint64_t)time(NULL)/30-1,totp) && !rd_otp_enroll(seed,totp));
            }
            if(live && run==3)swprintf(cmd,128,L".\\rd-client.exe");
            else if(live)swprintf(cmd,128,L".\\rd-test-host.exe --server");
            else if(run==3)swprintf(cmd,ARRAYSIZE(cmd),L"\"%ls\\rd-client.exe\" --loopback",host_path);
            else swprintf(cmd,128,L".\\%ls.exe --server --loopback --port %u",run?L"rd-test-host":L"rd-host",port);
            CHECK(launch(&server,cmd));
            if(run==3) {
                main_host=find_window(server.dwProcessId,L"RemoteDesktopUI");
                CHECK(main_host);
                panel=GetDlgItem(main_host,3300);
            } else panel=find_window(server.dwProcessId,L"#32770");
            CHECK(panel&&GetDlgItem(panel,1110));
            CHECK(!GetDlgItem(panel,1103));
        }
        CHECK(issued(code,previous));
        if(run>=2 && !live) {
            SOCKET probe=rd_discovery_open(1);
            CHECK(probe!=INVALID_SOCKET);
            closesocket(probe);
        }
        if((run==2 || run==3) && !live) {
            PostMessageW(panel,WM_COMMAND,1116,0);
            HWND settings=prompt_for(server.dwProcessId,panel);
            CHECK(settings && GetDlgItem(settings,1603) && IsWindowVisible(GetDlgItem(settings,1604)));
            CHECK(IsDlgButtonChecked(settings,run==2?1605:1604)==BST_CHECKED);
            CHECK(!SendDlgItemMessageW(settings,1601,WM_GETTEXTLENGTH,0,0));
            CHECK(!!IsWindowVisible(GetDlgItem(settings,1601))==(run==2));
            CHECK(GetWindowLongPtrW(GetDlgItem(settings,1601),GWL_STYLE)&ES_PASSWORD);
            SendDlgItemMessageW(settings,1603,BM_CLICK,0,0);
            CHECK(!IsWindowEnabled(GetDlgItem(settings,1601)));
            SendDlgItemMessageW(settings,1605,BM_CLICK,0,0);
            CHECK(IsWindowVisible(GetDlgItem(settings,1601)));
            CHECK(!SendDlgItemMessageW(settings,1601,WM_GETTEXTLENGTH,0,0));
            if(run==3) {
                SendMessageW(settings,WM_COMMAND,IDOK,0);
                CHECK(IsWindowVisible(settings));
                SendDlgItemMessageW(settings,1604,BM_CLICK,0,0);
                CHECK(!IsWindowVisible(GetDlgItem(settings,1601)));
                CHECK(!SendDlgItemMessageW(settings,1601,WM_GETTEXTLENGTH,0,0));
            }
            PostMessageW(settings,WM_COMMAND,IDOK,0);
            for(int i=0;i<50 && IsWindow(settings);++i)Sleep(30);
            CHECK(!IsWindow(settings));
            CHECK(IsWindowEnabled(GetDlgItem(panel,1118)));
            puts("Network settings keep server addresses out of controls and preserve existing registration");
        }
        if(run==3 && !live) {
            CHECK(TerminateProcess(relay.hProcess,0));
            close_child(&relay,NULL);
            relay=(PROCESS_INFORMATION){0};
            CHECK(wait_flag(panel,1118,0));
            swprintf(cmd,128,L".\\rd-relay.exe --loopback --port %u",port);
            CHECK(launch(&relay,cmd));
            CHECK(wait_flag(panel,1118,1) && issued(code,previous));
            puts("Packaged ID server, no UDP listener, automatic re-registration after relay restart passed");
        }
        CHECK(SendDlgItemMessageA(panel,1101,WM_GETTEXT,sizeof(actual),(LPARAM)actual)==9);
        if(!run || (live && run==1))strcpy(id,actual);
        CHECK(!strcmp(id,actual));
        CHECK(!IsWindowVisible(GetDlgItem(panel,1102)));
        if (!run) {
            char ip[16];
            uint16_t resolved=0;
            CHECK(!rd_discovery_resolve(id,1,ip,&resolved) && !strcmp(ip,"127.0.0.1") && resolved==port);
            strcpy(previous,code);
            SendDlgItemMessageW(panel,1120,BM_CLICK,0,0);
            CHECK(issued(code,previous));
            unsigned char key[16];
            CHECK(!rd_password_key(id,previous,key));
            rd_transport_config bad;
            rd_transport_config_default(&bad);
            bad.bind_address="127.0.0.1";
            bad.pairing_key=key;
            bad.port=port;
            rd_transport *wrong=rd_transport_create(&bad);
            CHECK(wrong && rd_transport_start(wrong,NULL)!=0);
            rd_transport_destroy(wrong);
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1110)));
            puts("LAN ID resolution and expired password rejection passed");
        }
#ifdef RD_TEST_PHONE_PEER
        if(run==2&&!live) {
            PostMessageW(panel,WM_COMMAND,1130,0);
            HWND prefs=prompt_for(server.dwProcessId,panel);
            CHECK(prefs&&GetDlgItem(prefs,1814));
            for(int i=1811;i<=1812;i++)CHECK(SendDlgItemMessageW(prefs,i,WM_SETTEXT,0,(LPARAM)L"Сеанс-42"));
            SendMessageW(prefs,WM_COMMAND,IDOK,0);
            for(int i=0;i<100&&IsWindow(prefs);i++)Sleep(20);
            CHECK(!IsWindow(prefs));
            for(int method=0;method<3;method++){
                strcpy(previous,code);CHECK(issued(code,previous));
                CHECK(phone_windows_login(panel,port+1,id,method==0?NULL:method==1?code:"Сеанс-42",method==2));
                CHECK(wait_flag(panel,1114,0));
            }
            puts("Phone to Windows across two relays passed for ID approval, one-time and permanent password");
            strcpy(previous,code);CHECK(issued(code,previous));
            /* The next packaged host may be 1.0.0. Give it its original
               profile, without the mobile test's new full-access policy. */
            wchar_t phone_policy[MAX_PATH];
            CHECK(!rd_profile_path(phone_policy,L"access.dat")&&DeleteFileW(phone_policy));
        }
#endif
        if(run==2&&!live) {
            CHECK(!BCryptGenRandom(NULL,seed,sizeof(seed),BCRYPT_USE_SYSTEM_PREFERRED_RNG));
            CHECK(!rd_otp_value(seed,(uint64_t)time(NULL)/30-1,totp)&&!rd_otp_enroll(seed,totp));
        }
        CHECK(run==3&&!live?use_package(client_path,port,previous_viewer):use_profile(client_path,run==2?port+1:0));
        /* Verify permission without starting real system audio on the private desktop. */
        wchar_t settings_path[MAX_PATH];
        swprintf(settings_path,MAX_PATH,L"%ls\\RemoteDesktop\\settings.ini",client_path);
        CHECK(WritePrivateProfileStringW(L"desktop",L"audio",L"0",settings_path));
        if(live)swprintf(cmd,128,L".\\rd-client.exe --outgoing");
        else if(run==3)swprintf(cmd,ARRAYSIZE(cmd),L"\"%ls\\rd-client.exe\" --outgoing --loopback",client_path);
        else swprintf(cmd,128,L".\\rd-client.exe --outgoing --loopback");
        CHECK(launch(&client,cmd));
        window=find_window(client.dwProcessId,L"RemoteDesktopUI");
        CHECK(window && GetDlgItem(window,3001) && !GetDlgItem(window,3002));
        if(!run){CHECK(caption_test(window));CHECK(tabs_switch());CHECK(agent_settings());}
        wchar_t label[16];
        rd_id_label(label,id);
        if(run==2) {
            CHECK(IsWindowVisible(GetDlgItem(window,3100)));
            SendDlgItemMessageW(window,3100,BM_CLICK,0,0);
            wchar_t selected[20]={0};
            SendDlgItemMessageW(window,3001,WM_GETTEXT,20,(LPARAM)selected);
            CHECK(!wcscmp(label,selected));
        } else CHECK(SendDlgItemMessageW(window,3001,WM_SETTEXT,0,(LPARAM)label));
        if(run==1)SendDlgItemMessageW(window,3004,BM_CLICK,0,0);
        int test_draft=run==3&&!live&&!previous_host;
        if(test_draft){
            SendMessageW(main_host,WM_COMMAND,RD_UI_BTN_SETTINGS,0);
            HWND tab=GetDlgItem(main_host,RD_SETTINGS_TAB),body=GetDlgItem(tab,RD_SETTINGS_BODY);
            CHECK(IsWindowVisible(body));
            SendMessageW(tab,WM_COMMAND,2100,0);
            CHECK(IsWindowVisible(GetDlgItem(body,2140))&&IsDlgButtonChecked(body,2140));
            SendDlgItemMessageW(body,2140,BM_CLICK,0,0);
            CHECK(!IsDlgButtonChecked(body,2140));
        }
        int by_id=!live&&run<3;
        PostMessageW(window,WM_COMMAND,by_id?RD_UI_BTN_CONNECT:run==3?3007:3016,0);
        HWND pending=NULL;
        if(by_id) {
            CHECK(wait_flag(panel,1110,1)&&frame(0)&&!IsWindowEnabled(GetDlgItem(panel,1114)));
            CHECK(IsDlgButtonChecked(panel,1105)&&IsDlgButtonChecked(panel,1106)&&IsDlgButtonChecked(panel,1117));
            CHECK(!IsDlgButtonChecked(panel,1107));
            CHECK(wait_flag(window,RD_UI_BTN_LOGIN,1));
            PostMessageW(window,WM_COMMAND,RD_UI_BTN_LOGIN,0);
            pending=prompt_for(client.dwProcessId,NULL);
            CHECK(pending&&GetDlgItem(pending,3003)&&IsWindowEnabled(GetDlgItem(panel,1110))&&frame(0));
            if(run==2) {
                CHECK(SendDlgItemMessageA(pending,3003,WM_SETTEXT,0,(LPARAM)"partial"));
                SendMessageW(pending,WM_COMMAND,IDCANCEL,0);
                CHECK(IsWindowEnabled(GetDlgItem(panel,1110))&&frame(0));
                PostMessageW(window,WM_COMMAND,RD_UI_BTN_LOGIN,0);
            } else CHECK(SendDlgItemMessageA(pending,3003,WM_SETTEXT,0,(LPARAM)"partial"));
        }
        if(!by_id||run==2) {
        HWND password=prompt_for(client.dwProcessId,NULL);
        CHECK(password && GetDlgItem(password,3003));
        CHECK(!SendDlgItemMessageW(password,3003,WM_GETTEXTLENGTH,0,0));
        CHECK(SendDlgItemMessageA(password,3003,WM_SETTEXT,0,(LPARAM)code));
        strcpy(previous,code);
        SecureZeroMemory(code,sizeof(code));
        PostMessageW(password,WM_COMMAND,IDOK,0);
        if(run==3||run==2) {
            HWND confirm=prompt_for(client.dwProcessId,password);
            if(!confirm)confirm=prompt_for(client.dwProcessId,NULL);
            CHECK(confirm && GetDlgItem(confirm,1704));
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1110)));
            PostMessageW(panel,WM_COMMAND,1110,0);
            CHECK(frame(0)&&!IsWindowEnabled(GetDlgItem(panel,1113)));
            CHECK(!rd_otp_value(seed,(uint64_t)time(NULL)/30,totp));
            CHECK(SendDlgItemMessageA(confirm,1704,WM_SETTEXT,0,(LPARAM)totp));
            PostMessageW(confirm,WM_COMMAND,IDOK,0);
            puts(run==2?"Second factor required after switching from a pending ID request":"Second factor required before file access");
        }
        }
        if(run==3&&previous_host) {
            /* Older hosts required explicit owner approval after the second
             * factor. New hosts can enable the file-only session immediately. */
            for(int i=0;i<400&&!IsWindowEnabled(GetDlgItem(panel,1110))&&
                     !IsWindowEnabled(GetDlgItem(panel,1113));i++)Sleep(25);
            CHECK(frame(0));
            if(IsWindowEnabled(GetDlgItem(panel,1110)))PostMessageW(panel,WM_COMMAND,1110,0);
        }
        if (!run) {
            PostMessageW(panel,WM_COMMAND,1111,0);
            CHECK(wait_flag(panel,1110,0) && wait_flag(panel,1114,0) && frame(0));
            for(int i=0;i<100&&IsWindow(pending);i++)Sleep(20);
            CHECK(!IsWindow(pending));
            puts("Owner refusal while entering a password closed the prompt without a frame");
        } else if (run==3) {
            CHECK(wait_flag(panel,1113,1));
            if(test_draft)CHECK(IsWindowVisible(panel)&&!IsWindowVisible(GetDlgItem(main_host,RD_SETTINGS_TAB)));
            CHECK(wait_flag(panel,1105,0));
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1107)));
            CHECK(wait_flag(window,RD_UI_BTN_FILE_XFER,1));
            CHECK(frame(0)&&IsWindowVisible(GetDlgItem(window,RD_UI_BTN_OFFER)));
            if(!live&&!previous_host&&!previous_viewer){
                CHECK(IsWindowVisible(GetDlgItem(panel,1136)));
                PostMessageW(panel,WM_COMMAND,1136,0);
                HWND device=prompt_for(server.dwProcessId,main_host);
                CHECK(device&&GetDlgItem(device,2208));
                CHECK(!IsDlgButtonChecked(device,2209)&&!IsDlgButtonChecked(device,2210));
                SendDlgItemMessageW(device,2208,WM_SETTEXT,0,(LPARAM)L"Первый компьютер");
                SendDlgItemMessageW(device,2210,BM_CLICK,0,0);
                CHECK(IsDlgButtonChecked(device,2210)==BST_CHECKED);
                SendMessageW(device,WM_COMMAND,IDOK,0);
                for(int i=0;i<100&&IsWindow(device);i++)Sleep(20);
                CHECK(!IsWindow(device));
                CHECK(wait_flag(panel,1113,1));
                puts("Signed viewer identity and owner-confirmed file permission passed");
            }
            CHECK(file_round_trip(0)&&frame(0));
            CHECK(chat_round_trip() && frame(0));
            PostMessageW(window,WM_COMMAND,RD_UI_BTN_DISCONNECT,0);
            CHECK(wait_flag(panel,1110,0) && wait_flag(panel,1114,0) && frame(0));
            if(test_draft){
                SendMessageW(main_host,WM_COMMAND,RD_UI_BTN_SETTINGS,0);
                HWND tab=GetDlgItem(main_host,RD_SETTINGS_TAB),body=GetDlgItem(tab,RD_SETTINGS_BODY);
                CHECK(IsWindowVisible(GetDlgItem(body,2140))&&!IsDlgButtonChecked(body,2140));
                SendMessageW(tab,WM_COMMAND,IDCANCEL,0);
                puts("Incoming session took priority, then restored the original settings draft");
            }
            puts("Stable ID, two packaged apps, file-only session and chat via relay passed without video");
        } else {
            if(by_id&&run==1)PostMessageW(panel,WM_COMMAND,1110,0);
            CHECK(wait_flag(panel,1114,1));
            CHECK(frame(1));
            if(by_id&&run==1) {
                CHECK(IsWindow(pending)&&!IsWindowVisible(GetDlgItem(pending,3003)));
                CHECK(!SendDlgItemMessageW(pending,3003,WM_GETTEXTLENGTH,0,0));
                SendMessageW(pending,WM_COMMAND,IDOK,0);
                puts("Owner approval cleared the open password prompt without another login");
            }
            CHECK(IsDlgButtonChecked(panel,1105)&&IsDlgButtonChecked(panel,1106)&&IsDlgButtonChecked(panel,1117));
            CHECK(!IsDlgButtonChecked(panel,1107)&&wait_flag(window,RD_UI_BTN_FILE_XFER,1));
            if(run==2)puts("Cancelled password entry kept the live request. Password switched over two relays without an owner click");
            CHECK(SendMessageW(window,RD_UI_FRAME_WIDTH,0,0)==800);
            if(!live&&run==2){
                CHECK(!rd_preview_stamp(id));
                SendMessageW(window,WM_COMMAND,RD_UI_PREVIEW,0);
                void *thumbnail=rd_preview_load(id);
                CHECK(thumbnail!=NULL);
                rd_preview_free(thumbnail);
                rd_preview_remove(id);CHECK(!rd_preview_stamp(id));
                puts("Explicit card preview, per-user protection, removal passed");
            }
            CHECK(select_screen(1,640)&&select_screen(0,800));
            puts("Viewer switched 1 -> 2 -> 1 with matching frame sizes and no host dialog");
            if(live) {
                for(int sample=0;sample<4;sample++) {
                    Sleep(1600);
                    long ms=(long)SendMessageW(window,RD_UI_LATENCY,0,0);
                    printf("Application RTT %ld ms\n",ms);
                    CHECK(ms>0 && frame(1));
                }
            }
            SendDlgItemMessageW(panel,1106,BM_CLICK,0,0);
            CHECK(wait_flag(panel,1112,0));
            SendDlgItemMessageW(panel,1106,BM_CLICK,0,0);
            CHECK(wait_flag(panel,1112,1));
            if (run==1) {
                if(!live)CHECK(session_settings());
                /* The host may grant access before the relay delivers the
                   permission update to the viewer. */
                CHECK(wait_flag(window,RD_UI_BTN_FILE_XFER,1));
                SendMessageW(window,WM_COMMAND,RD_UI_BTN_ZOOM,0);
                CHECK(frame(1) && GetDlgItem(window,1090));
                SendMessageW(window,WM_COMMAND,RD_UI_BTN_ZOOM,0);
                SendMessageW(window,WM_COMMAND,RD_UI_BTN_FILE_XFER,0);
                CHECK(IsWindowVisible(GetDlgItem(window,4401))&&IsWindowVisible(GetDlgItem(window,4402)));
                CHECK(!IsWindowVisible(GetDlgItem(window,1090)));
                CHECK(file_round_trip(0));
                if(!live){
                    Sleep(250);
                    CHECK(file_round_trip(2));
                    CHECK(!IsWindowEnabled(GetDlgItem(window,4404)));
                }
                SendMessageW(window,WM_COMMAND,4406,0);
                CHECK(IsWindowVisible(GetDlgItem(window,1090))&&!IsWindowVisible(GetDlgItem(window,4401)));
                if(!live) {
                    Sleep(250);
                    CHECK(file_round_trip(1));
                    puts("Print job saved byte for byte, PDF opening declined");
                }
                puts(live?"Internet session, 256 KiB matched byte for byte":"9 MiB + 64 KiB transfer matched byte for byte");
                CHECK(chat_round_trip());
                puts("Bidirectional chat passed");
            }
            if (run==2) {
                CHECK(mcp("session_status","No active",0));
                CHECK(agent_request(MODERN_MCP,"session_status","No active",0));
                CHECK(agent_request(JSON_CLI,"session_status","No active",0));
                SendDlgItemMessageW(panel,1107,BM_CLICK,0,0);
                Sleep(200);
                PostMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
                HWND allow=prompt_for(client.dwProcessId,NULL);
                CHECK(allow);
                PostMessageW(allow,WM_COMMAND,IDYES,0);
                Sleep(400);
                CHECK(mcp("session_status","Connected.",0));
                CHECK(mcp("screenshot","image/jpeg",0));
                CHECK(agent_request(MODERN_MCP,"session_status","Connected.",0));
                CHECK(agent_request(MODERN_MCP,"screenshot","image/jpeg",0));
                CHECK(agent_request(JSON_CLI,"session_status","Connected.",0));
                CHECK(agent_request(JSON_CLI,"screenshot","image/jpeg",0));
                CHECK(agent_request(JSON_CLI,"list_monitors","monitors",0));
                CHECK(agent_request(MODERN_MCP,"select_monitor","Declined",1));
                CHECK(agent_request(JSON_CLI,"wait_for_window","within the requested timeout",3));
                CHECK(agent_request(JSON_CLI,"click","Declined",1));
                CHECK(agent_request(MODERN_MCP,"click","Declined",1));
                CHECK(mcp("click","Declined",1));
                CHECK(mcp("move_mouse","Session closed",2));
                CHECK(mcp("session_status","No active",0));
                PostMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
                allow=prompt_for(client.dwProcessId,NULL);
                CHECK(allow);
                PostMessageW(allow,WM_COMMAND,IDYES,0);
                Sleep(300);
                CHECK(mcp("session_status","Connected.",0));
                CHECK(mcp("stop_agent","AI access stopped",0));
                Sleep(700);CHECK(mcp("session_status","No active",0));
                PostMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
                allow=prompt_for(client.dwProcessId,NULL);CHECK(allow);
                PostMessageW(allow,WM_COMMAND,IDYES,0);Sleep(400);
                CHECK(mcp("session_status","Connected.",0));
                SendMessageW(panel,WM_HOTKEY,2,0);
                Sleep(300);
                CHECK(mcp("session_status","No active",0));
                CHECK(agent_request(MODERN_MCP,"session_status","No active",0));
                CHECK(agent_request(JSON_CLI,"session_status","No active",0));
                puts("Legacy MCP, modern MCP and JSON CLI: screenshots, denied actions and revocation passed");
                CHECK(enable_agents());
                CHECK(agent_request(MODERN_MCP,"select_monitor","Action completed",3));
                CHECK(wait_screen(1,640)&&!IsDlgButtonChecked(panel,1107));
                CHECK(mcp("session_status","No active",0));
                CHECK(select_screen(0,800));
                puts("Agent monitor switch required renewed consent");
                HWND test=CreateWindowExW(0,L"STATIC",L"RD synthetic scoped application",
                    WS_OVERLAPPEDWINDOW|WS_VISIBLE,20,20,240,180,NULL,NULL,GetModuleHandleW(NULL),NULL);
                CHECK(test&&choose_agent_window(test));
                CHECK(enable_agents());
                CHECK(mcp("session_status","One window only",0));
                CHECK(mcp("screenshot","Unavailable in single-window",0));
                CHECK(mcp("list_monitors","Restricted",0));
                CHECK(mcp("select_monitor","Unavailable in single-window",0));
                CHECK(DestroyWindow(test));
                for(int i=0;i<60&&IsDlgButtonChecked(panel,1107);i++)Sleep(50);
                CHECK(!IsDlgButtonChecked(panel,1107));
                Sleep(200);
                CHECK(mcp("session_status","No active",0));
                CHECK(choose_agent_window(NULL));
                puts("One-window mode rejected screenshot and monitor access and ended on window close");
            }
            PostMessageW(window,WM_COMMAND,RD_UI_BTN_DISCONNECT,0);
            CHECK(wait_flag(panel,1110,0) && wait_flag(panel,1114,0) && frame(0));
            puts("Full human permissions, exchange toggled, session closed");
            if(run==1&&!live) {
                CHECK(issued(code,previous));
                PostMessageW(panel,WM_COMMAND,1130,0);
                HWND prefs=prompt_for(server.dwProcessId,panel);
                CHECK(prefs&&GetDlgItem(prefs,1814));
                CHECK(SendDlgItemMessageW(prefs,1814,CB_GETCURSEL,0,0)==RD_POLICY_FULL);
                const wchar_t sample[]=L"Сеанс-42";
                for(int i=1811;i<=1812;i++)CHECK(SendDlgItemMessageW(prefs,i,WM_SETTEXT,0,(LPARAM)L"Сеанс-4"));
                SendMessageW(prefs,WM_COMMAND,IDOK,0);
                CHECK(IsWindow(prefs));
                for(int i=1811;i<=1812;i++)CHECK(SendDlgItemMessageW(prefs,i,WM_SETTEXT,0,(LPARAM)sample));
                PostMessageW(prefs,WM_COMMAND,IDOK,0);
                for(int n=0;n<200&&IsWindow(prefs);n++)Sleep(25);
                CHECK(!IsWindow(prefs));
                for(int mode=0;mode<4;mode++) {
                    strcpy(previous,code);CHECK(issued(code,previous));
                    if(mode>=2) {
                        PostMessageW(panel,WM_COMMAND,1130,0);
                        prefs=prompt_for(server.dwProcessId,panel);
                        CHECK(prefs&&!SendDlgItemMessageW(prefs,1811,WM_GETTEXTLENGTH,0,0));
                        CHECK(!SendDlgItemMessageW(prefs,1812,WM_GETTEXTLENGTH,0,0));
                        SendDlgItemMessageW(prefs,1814,CB_SETCURSEL,mode==2?RD_POLICY_CONTROL:RD_POLICY_CONFIRM,0);
                        SendMessageW(prefs,WM_COMMAND,IDOK,0);
                        strcpy(previous,code);CHECK(issued(code,previous));
                    }
                    CHECK(SendDlgItemMessageW(window,3001,WM_SETTEXT,0,(LPARAM)label));
                    if(mode==1) {
                        PostMessageW(window,WM_COMMAND,RD_UI_BTN_CONNECT,0);
                        CHECK(wait_flag(panel,1110,1)&&frame(0));
                        for(int i=0;i<100&&!IsWindowVisible(GetDlgItem(window,RD_UI_BTN_LOGIN));i++)Sleep(20);
                        CHECK(IsWindowVisible(GetDlgItem(window,RD_UI_BTN_LOGIN)));
                        PostMessageW(window,WM_COMMAND,RD_UI_BTN_LOGIN,0);
                    } else PostMessageW(window,WM_COMMAND,3016,0);
                    HWND login=prompt_for(client.dwProcessId,NULL);
                    CHECK(login&&GetDlgItem(login,3008));
                    if(mode!=1){
                        CHECK(SendDlgItemMessageW(login,3003,WM_SETTEXT,0,(LPARAM)sample));
                        CHECK(!IsWindowVisible(GetDlgItem(login,3008)));
                    } else {
                        CHECK(SendDlgItemMessageA(login,3003,WM_SETTEXT,0,(LPARAM)code));
                        CHECK(IsWindowVisible(GetDlgItem(login,3008)));
                    }
                    PostMessageW(login,WM_COMMAND,IDOK,0);
                    if(mode==3) {
                        CHECK(wait_flag(panel,1110,1)&&frame(0)&&!IsWindowEnabled(GetDlgItem(panel,1114)));
                        PostMessageW(panel,WM_COMMAND,1110,0);
                    }
                    CHECK(frame(1));
                    CHECK(!!IsDlgButtonChecked(panel,1105)==(mode!=3));
                    CHECK(!IsWindowEnabled(GetDlgItem(window,RD_UI_BTN_AI)));
                    CHECK(wait_flag(window,RD_UI_BTN_FILE_XFER,mode<2));
                    PostMessageW(window,WM_COMMAND,RD_UI_BTN_DISCONNECT,0);
                    CHECK(wait_flag(panel,1114,0)&&frame(0));
                }
                wchar_t policy[MAX_PATH];
                swprintf(policy,MAX_PATH,L"%ls\\RemoteDesktop\\access.dat",host_path);
                CHECK(DeleteFileW(policy));
                puts("Eight-character persistent password, one-time code and saved control/manual restrictions passed");
            }
        }
        close_child(&client,window);
        if(run==1||run==2) {
            CHECK(check_book(client_path,id,previous));
            puts("History remembers ID without the password or resolved IP");
        }
        client=(PROCESS_INFORMATION){0};
        window=NULL;
    }
    result=0;
cleanup:
    close_child(&client,window);
    close_child(&server,main_host?main_host:panel);
    if (relay.hProcess) TerminateProcess(relay.hProcess,0);
    close_child(&relay,NULL);
    if (partner.hProcess) TerminateProcess(partner.hProcess,0);
    close_child(&partner,NULL);
    remove_profile(host_path);
    remove_profile(client_path);
    return result;
}
