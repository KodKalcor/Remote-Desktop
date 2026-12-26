/* Opt-in desktop smoke test. Only drives the two child windows started here.
 * No global input, no remote access, no screen pixels leave this machine. */
#include "rd_ui.h"
#include "rd_session.h"
#include <stdio.h>

static PROCESS_INFORMATION server,client,relay;
static HWND panel,window;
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
            if (owner==pid) return current;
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
static void close_child(PROCESS_INFORMATION *p,HWND h) {
    if (!p->hProcess) return;
    if (h) PostMessageW(h,WM_CLOSE,0,0);
    if (WaitForSingleObject(p->hProcess,2000)==WAIT_TIMEOUT) TerminateProcess(p->hProcess,1);
    CloseHandle(p->hThread);
    CloseHandle(p->hProcess);
}
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
int main(void) {
    int result=1;
    unsigned port=30000+(GetCurrentProcessId()%25000);
    wchar_t cmd[128];
    swprintf(cmd,128,L".\\rd-host.exe --server --loopback --port %u",port);
    CHECK(launch(&server,cmd));
    panel=find_window(server.dwProcessId,L"#32770");
    CHECK(panel && GetDlgItem(panel,1110));
    char code[64]={0};
    for (int run=0;run<3;run++) {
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
        HWND prompt=find_window(client.dwProcessId,L"#32770");
        window=find_window(client.dwProcessId,L"RemoteDesktopUI");
        CHECK(prompt && window && GetDlgItem(prompt,1004));
        CHECK(SendDlgItemMessageA(prompt,1004,WM_SETTEXT,0,(LPARAM)code));
        SecureZeroMemory(code,sizeof(code));
        PostMessageW(prompt,WM_COMMAND,IDOK,0);
        CHECK(wait_flag(panel,1110,1));
        CHECK(!IsWindowEnabled(GetDlgItem(panel,1114)) && frame(0));
        if (!run) {
            PostMessageW(panel,WM_COMMAND,1111,0);
            CHECK(wait_flag(panel,1111,0) && frame(0));
            puts("First request refused, no frame");
        } else {
            PostMessageW(panel,WM_COMMAND,1110,0);
            CHECK(wait_flag(panel,1114,1));
            CHECK(frame(1));
            CHECK(!IsWindowEnabled(GetDlgItem(panel,1112)));
            SendDlgItemMessageW(panel,1106,BM_CLICK,0,0);
            CHECK(wait_flag(panel,1112,1));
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
    close_child(&server,panel);
    if (relay.hProcess) TerminateProcess(relay.hProcess,0);
    close_child(&relay,NULL);
    return result;
}
