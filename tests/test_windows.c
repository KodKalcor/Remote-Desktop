/* Opt-in desktop smoke test. Only drives the two child windows started here.
 * No global input, no remote access, no screen pixels leave this machine. */
#include "rd_ui.h"
#include "rd_session.h"
#include <stdio.h>

static PROCESS_INFORMATION server,client,relay;
static HWND panel,window;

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

static int file_round_trip(void) {
    wchar_t dir[MAX_PATH],src[MAX_PATH],dst[MAX_PATH];
    DWORD len=GetTempPathW(MAX_PATH,dir);
    if (!len || len>=MAX_PATH-50) return 0;
    swprintf(src,MAX_PATH,L"%lsrd-%lu-%llu-in.bin",dir,GetCurrentProcessId(),GetTickCount64());
    swprintf(dst,MAX_PATH,L"%lsrd-%lu-%llu-out.bin",dir,GetCurrentProcessId(),GetTickCount64());
    if (GetFileAttributesW(dst)!=INVALID_FILE_ATTRIBUTES) return 0;
    HANDLE f=CreateFileW(src,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return 0;
    unsigned char data[65536],actual[65536];
    DWORD n;
    for (size_t j=0;j<sizeof(data);++j) data[j]=(unsigned char)(j*31);
    for (int i=0;i<145;++i) {
        data[0]=(unsigned char)i;
        if (!WriteFile(f,data,sizeof(data),&n,NULL) || n!=sizeof(data)) { CloseHandle(f); return 0; }
    }
    CloseHandle(f);
    PostMessageW(window,WM_COMMAND,RD_UI_BTN_FILE_XFER,0);
    if (!dialog_file(prompt_for(client.dwProcessId,NULL),src)) {
        fprintf(stderr,"File picker missing\n"); DeleteFileW(src); return 0;
    }
    if (!dialog_file(prompt_for(server.dwProcessId,panel),dst)) {
        fprintf(stderr,"Save dialog missing\n"); DeleteFileW(src); return 0;
    }
    for (int i=0;i<400 && GetFileAttributesW(dst)==INVALID_FILE_ATTRIBUTES;++i) {
        if (i%60==59) {
            char msg[512];
            wchar_t status[256]={0};
            SendDlgItemMessageW(panel,1108,WM_GETTEXT,256,(LPARAM)status);
            WideCharToMultiByte(CP_UTF8,0,status,-1,msg,sizeof(msg),NULL,NULL);
            fprintf(stderr,"Transfer progress: %s\n",msg);
        }
        Sleep(50);
    }
    f=CreateFileW(dst,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if (f==INVALID_HANDLE_VALUE) {
        fprintf(stderr,"File not delivered\n");
        DeleteFileW(src);
        return 0;
    }
    int ok=1;
    for (int i=0;i<145;++i) {
        data[0]=(unsigned char)i;
        if (!ReadFile(f,actual,sizeof(actual),&n,NULL) || n!=sizeof(data) || memcmp(data,actual,n)) ok=0;
    }
    if (!ReadFile(f,actual,1,&n,NULL) || n) ok=0;
    CloseHandle(f);
    if (ok) DeleteFileW(dst);
    DeleteFileW(src);
    return ok;
}

/* Exercise stdio and the actual local bridge. Discard all image bytes. */
static int mcp(const char *tool,const char *expected,int deny) {
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    HANDLE in,write_end,out,read_end;
    if (!CreatePipe(&in,&write_end,&sa,0) || !CreatePipe(&read_end,&out,&sa,0)) return 0;
    SetHandleInformation(write_end,HANDLE_FLAG_INHERIT,0);
    SetHandleInformation(read_end,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW si={.cb=sizeof(si),.dwFlags=STARTF_USESTDHANDLES,.hStdInput=in,
                     .hStdOutput=out,.hStdError=out};
    PROCESS_INFORMATION process={0};
    wchar_t cmd[]=L".\\rd-codex.exe";
    if (!CreateProcessW(NULL,cmd,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&process)) return 0;
    CloseHandle(in);
    CloseHandle(out);
    char rpc[1024];
    int n=snprintf(rpc,sizeof(rpc),
        "{\"id\":\"one\",\"jsonrpc\":\"2.0\",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":%s}}\n",
        tool,deny?"{\"x\":10,\"y\":10}":"{}");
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
            } else PostMessageW(dialog,TDM_CLICK_BUTTON,IDNO,0);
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
    return (!deny || prompted) && strstr(prefix,expected)!=NULL;
}
static int launch(PROCESS_INFORMATION *p, wchar_t *cmd) {
    STARTUPINFOW si={.cb=sizeof(si)};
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
    for (int i=0;i<140;++i) {
        if (!!IsWindowEnabled(GetDlgItem(h,id))==expected) return 1;
        Sleep(40);
    }
    return 0;
}
static int frame(int expected) {
    for (int i=0;i<150;++i) {
        if (!!SendMessageW(window,RD_UI_FRAME_READY,0,0)==expected) return 1;
        Sleep(40);
    }
    return 0;
}
static int chat_round_trip(void) {
    PostMessageW(window,WM_COMMAND,RD_UI_BTN_CHAT,0);
    HWND chat=prompt_for(client.dwProcessId,NULL);
    if(!chat || !GetDlgItem(chat,1402))return 0;
    SendDlgItemMessageW(chat,1402,WM_SETTEXT,0,(LPARAM)L"client-to-host");
    PostMessageW(chat,WM_COMMAND,IDOK,0);
    HWND host_chat=prompt_for(server.dwProcessId,panel);
    if(!host_chat || !GetDlgItem(host_chat,1401))return 0;
    wchar_t text[512]={0};
    SendDlgItemMessageW(host_chat,1401,WM_GETTEXT,512,(LPARAM)text);
    if (!wcsstr(text,L"client-to-host"))return 0;
    SendDlgItemMessageW(host_chat,1402,WM_SETTEXT,0,(LPARAM)L"host-to-client");
    PostMessageW(host_chat,WM_COMMAND,IDOK,0);
    for(int i=0;i<80;i++) {
        Sleep(40);
        SendDlgItemMessageW(chat,1401,WM_GETTEXT,512,(LPARAM)text);
        if(wcsstr(text,L"host-to-client") && wcsstr(text,L"client-to-host")) {
            PostMessageW(chat,WM_CLOSE,0,0);
            PostMessageW(host_chat,WM_CLOSE,0,0);
            return 1;
        }
    }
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
int main(void) {
    HWND main_host=NULL;
    int result=1;
    unsigned port=30000+(GetCurrentProcessId()%25000);
    wchar_t cmd[128];
    swprintf(cmd,128,L".\\rd-host.exe --server --loopback --port %u",port);
    CHECK(launch(&server,cmd));
    panel=find_window(server.dwProcessId,L"#32770");
    CHECK(panel && GetDlgItem(panel,1110));
    char code[64]={0};
    for (int run=0;run<4;run++) {
        if (run==3) {
            close_child(&server,panel);
            server=(PROCESS_INFORMATION){0};
            swprintf(cmd,128,L".\\rd-client.exe");
            CHECK(launch(&server,cmd));
            main_host=find_window(server.dwProcessId,L"RemoteDesktopUI");
            CHECK(main_host);
            panel=GetDlgItem(main_host,3300);
            CHECK(panel);
            ++port;
            swprintf(cmd,128,L"%u",port);
            SendDlgItemMessageW(panel,1102,WM_SETTEXT,0,(LPARAM)cmd);
            SendDlgItemMessageA(panel,1101,WM_SETTEXT,0,(LPARAM)"127.0.0.1");
        }
        if (run==2) {
            ++port;
            swprintf(cmd,128,L".\\rd-relay.exe --loopback --port %u",port);
            CHECK(launch(&relay,cmd));
            SendDlgItemMessageW(panel,1116,BM_CLICK,0,0);
            swprintf(cmd,128,L"%u",port);
            SendDlgItemMessageW(panel,1102,WM_SETTEXT,0,(LPARAM)cmd);
            SendDlgItemMessageA(panel,1101,WM_SETTEXT,0,(LPARAM)"127.0.0.1");
            Sleep(350);
        }
        PostMessageW(panel,WM_COMMAND,1110,0);
        CHECK(wait_flag(panel,1110,0));
        CHECK(SendDlgItemMessageA(panel,1104,WM_GETTEXT,sizeof(code),(LPARAM)code)==(run==2?45:35));
        if (!run) {
            rd_transport_config bad;
            rd_transport_config_default(&bad);
            unsigned char key[16];
            CHECK(!rd_pair_parse(code,key));
            key[0]^=1;
            bad.pairing_key=key;
            bad.port=port;
            rd_transport *wrong=rd_transport_create(&bad);
            CHECK(wrong && rd_transport_start(wrong,NULL)!=0);
            rd_transport_destroy(wrong);
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1110)));
            puts("Incorrect key rejected");
        }
        swprintf(cmd,128,L".\\rd-client.exe --host 127.0.0.1 --port %u",port);
        CHECK(launch(&client,cmd));
        window=find_window(client.dwProcessId,L"RemoteDesktopUI");
        CHECK(window && GetDlgItem(window,3003));
        if (run==3) {
            char full[128];
            snprintf(full,sizeof(full),"127.0.0.1:%u %s",port,code);
            CHECK(SendDlgItemMessageA(window,3001,WM_SETTEXT,0,(LPARAM)full));
            SecureZeroMemory(full,sizeof(full));
        } else CHECK(SendDlgItemMessageA(window,3003,WM_SETTEXT,0,(LPARAM)code));
        SecureZeroMemory(code,sizeof(code));
        PostMessageW(window,WM_COMMAND,run==3?3007:RD_UI_BTN_CONNECT,0);
        CHECK(wait_flag(panel,1110,1));
        CHECK(!IsWindowEnabled(GetDlgItem(panel,1114)) && frame(0));
        if (!run) {
            PostMessageW(panel,WM_COMMAND,1111,0);
            CHECK(wait_flag(panel,1111,0) && frame(0));
            puts("First request refused, no frame");
        } else if (run==3) {
            CHECK(wait_flag(panel,1105,0));
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1107)));
            PostMessageW(panel,WM_COMMAND,1110,0);
            CHECK(wait_flag(panel,1113,1));
            Sleep(300);
            CHECK(frame(0)&&IsWindowVisible(GetDlgItem(window,RD_UI_BTN_OFFER)));
            CHECK(file_round_trip()&&frame(0));
            CHECK(chat_round_trip() && frame(0));
            PostMessageW(window,WM_COMMAND,RD_UI_BTN_DISCONNECT,0);
            CHECK(wait_flag(panel,1111,0) && frame(0));
            puts("Embedded host, invitation paste and file-only session passed without video");
        } else {
            PostMessageW(panel,WM_COMMAND,1110,0);
            CHECK(wait_flag(panel,1114,1));
            CHECK(frame(1));
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1112)));
            SendDlgItemMessageW(panel,1106,BM_CLICK,0,0);
            CHECK(wait_flag(panel,1112,1));
            if (run==1) {
                Sleep(200);
                SendMessageW(window,WM_COMMAND,RD_UI_BTN_ZOOM,0);
                CHECK(frame(1) && GetDlgItem(window,1090));
                SendMessageW(window,WM_COMMAND,RD_UI_BTN_ZOOM,0);
                CHECK(file_round_trip());
                puts("9 MiB + 64 KiB transfer matched byte for byte");
                CHECK(chat_round_trip());
                puts("Bidirectional chat passed");
            }
            if (run==2) {
                CHECK(mcp("session_status","No active",0));
                SendDlgItemMessageW(panel,1105,BM_CLICK,0,0);
                SendDlgItemMessageW(panel,1107,BM_CLICK,0,0);
                Sleep(200);
                PostMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
                HWND allow=prompt_for(client.dwProcessId,NULL);
                CHECK(allow);
                PostMessageW(allow,WM_COMMAND,IDYES,0);
                Sleep(400);
                CHECK(mcp("session_status","Connected.",0));
                CHECK(mcp("screenshot","image/jpeg",0));
                CHECK(mcp("click","Declined",1));
                CHECK(mcp("move_mouse","Session closed",2));
                CHECK(mcp("session_status","No active",0));
                PostMessageW(window,WM_COMMAND,RD_UI_BTN_AI,0);
                allow=prompt_for(client.dwProcessId,NULL);
                CHECK(allow);
                PostMessageW(allow,WM_COMMAND,IDYES,0);
                Sleep(300);
                CHECK(mcp("session_status","Connected.",0));
                SendDlgItemMessageW(panel,1107,BM_CLICK,0,0);
                Sleep(300);
                CHECK(mcp("session_status","No active",0));
                puts("Codex bridge, screenshot, denied action and revocation passed");
            }
            PostMessageW(window,WM_COMMAND,RD_UI_BTN_DISCONNECT,0);
            CHECK(wait_flag(panel,1111,0) && frame(0));
            puts("View-only frame displayed, exchange toggled, session closed");
        }
        close_child(&client,window);
        client=(PROCESS_INFORMATION){0};
        window=NULL;
    }
    result=0;
cleanup:
    close_child(&client,window);
    close_child(&server,main_host?main_host:panel);
    if (relay.hProcess) TerminateProcess(relay.hProcess,0);
    close_child(&relay,NULL);
    return result;
}
