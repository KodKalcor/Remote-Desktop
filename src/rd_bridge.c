#include "rd_agent.h"
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

void rd_pipe_name(wchar_t name[96]) {
    DWORD session=0;
    ProcessIdToSessionId(GetCurrentProcessId(),&session);
    swprintf(name,96,L"\\\\.\\pipe\\RemoteDesktop.MCP.v1.%lu",session);
}

/* Both programs must come from the same installation. */
int rd_sibling(DWORD pid,const wchar_t *file) {
    wchar_t mine[MAX_PATH],other[MAX_PATH];
    DWORD size=MAX_PATH;
    DWORD n=GetModuleFileNameW(NULL,mine,MAX_PATH);
    if (!n || n>=MAX_PATH) return 0;
    wchar_t *p=wcsrchr(mine,L'\\');
    if (!p || (size_t)(p-mine)+wcslen(file)+2>MAX_PATH) return 0;
    wcscpy(p+1,file);
    HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!proc) return 0;
    int match=QueryFullProcessImageNameW(proc,0,other,&size) && !_wcsicmp(other,mine);
    CloseHandle(proc);
    return match;
}

int rd_bridge_open(rd_bridge *b) {
    wchar_t name[96];
    rd_pipe_name(name);
    PSECURITY_DESCRIPTOR sd=NULL;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
          L"D:P(A;;GA;;;OW)",SDDL_REVISION_1,&sd,NULL)) return -1;
    SECURITY_ATTRIBUTES sa={sizeof(sa),sd,FALSE};
    HANDLE pipe=CreateNamedPipeW(name,PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,
        1,RD_IMAGE_LIMIT+1,RD_CALL_LIMIT,100,&sa);
    LocalFree(sd);
    if (pipe==INVALID_HANDLE_VALUE) return -1;
    *b=(rd_bridge){.pipe=pipe};
    return 0;
}

void rd_bridge_close(rd_bridge *b) {
    if (b->pipe) CloseHandle(b->pipe);
    *b=(rd_bridge){0};
}

static void reset(rd_bridge *b) {
    DisconnectNamedPipe(b->pipe);
    b->state=RD_LISTEN;
}

static void reply(rd_bridge *b,int kind,const void *data,size_t size) {
    uint8_t *buf=malloc(1+size);
    if (!buf) { reset(b); return; }
    buf[0]=(uint8_t)kind;
    memcpy(buf+1,data,size);
    DWORD written=0;
    BOOL ok=WriteFile(b->pipe,buf,(DWORD)(size+1),&written,NULL);
    free(buf);
    if (!ok || written!=size+1) { reset(b); return; }
    b->state=RD_SENT;
    b->since=GetTickCount64();
}

static void say(rd_bridge *b,int error,const char *s) {
    reply(b,error,s,strlen(s));
}

void rd_bridge_text(rd_bridge *b,uint32_t ticket,int success,const void *bytes,size_t n){
    if(!rd_bridge_pending(b,ticket))return;
    if(!n||n>RD_TEXT_LIMIT||memchr(bytes,0,n)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,(int)n,NULL,0))
        say(b,1,"Invalid text response");
    else reply(b,!success,bytes,n);
}
static void monitor_list(rd_bridge *b){
    if(b->restricted){say(b,1,"Restricted to one application window.");return;}
    if(!b->displays.count){say(b,1,"Display details unavailable.");return;}
    char data[1600];int used=snprintf(data,sizeof(data),"{\"active\":%u,\"monitors\":[",b->displays.active);
    for(unsigned i=0;i<b->displays.count;i++){
        int n=snprintf(data+used,sizeof(data)-used,"%s{\"monitor\":%u,\"width\":%u,\"height\":%u}",
                       i?",":"",i+1,b->displays.width[i],b->displays.height[i]);
        if(n<0||(size_t)n+3>=sizeof(data)-used){say(b,1,"Display list too large.");return;}
        used+=n;
    }
    strcpy(data+used,"]}");say(b,0,data);
}
void rd_bridge_answer(rd_bridge *b,int success) {
    if (b->pipe && b->state==RD_PENDING)
        say(b,!success,success ? "Action completed" : "Declined, expired or unavailable");
}

int rd_bridge_pending(rd_bridge *b,uint32_t ticket) {
    DWORD available;
    return b->pipe && b->state==RD_PENDING && b->ticket==ticket &&
           GetTickCount64()-b->since<45000 &&
           PeekNamedPipe(b->pipe,NULL,0,NULL,&available,NULL);
}

void rd_bridge_tick(rd_bridge *b,rd_connection *peer,int w,int h,
                    const uint8_t *jpeg,size_t size) {
    if (!b->pipe || !peer || !peer->authenticated) return;
    if(b->closing){
        DWORD remaining=0;
        if(!PeekNamedPipe(b->pipe,NULL,0,NULL,&remaining,NULL)||GetTickCount64()-b->since>600)
            rd_bridge_close(b);
        return;
    }
    if (b->state==RD_LISTEN) {
        if (!ConnectNamedPipe(b->pipe,NULL)) {
            DWORD err=GetLastError();
            if (err==ERROR_NO_DATA) reset(b);
            if (err!=ERROR_PIPE_CONNECTED) return;
        }
        ULONG pid=0;
        if (!GetNamedPipeClientProcessId(b->pipe,&pid) || !rd_sibling(pid,L"rd-mcp.exe")) {
            reset(b);
            return;
        }
        b->state=RD_READING;
        b->since=GetTickCount64();
    }
    ULONGLONG elapsed=GetTickCount64()-b->since;
    if (b->state==RD_PENDING) {
        /* Do not reuse the pipe for a later request until this reply arrives. */
        if (elapsed>45000) rd_bridge_close(b);
        return;
    }
    DWORD available=0;
    if (elapsed>5000 || !PeekNamedPipe(b->pipe,NULL,0,NULL,&available,NULL) ||
        available>RD_CALL_LIMIT) { reset(b); return; }
    if (b->state==RD_SENT || !available) return;
    char data[RD_CALL_LIMIT];
    DWORD length=0;
    if (!ReadFile(b->pipe,data,sizeof(data),&length,NULL)) { reset(b); return; }
    rd_call c;
    if (rd_parse_call(data,length,w,h,&c)) {
        say(b,1,"Invalid tool, arguments or coordinates");
    } else if (c.tool==RD_STATUS) {
        char status[160];
        snprintf(status,sizeof(status),"Connected. Shared screen: %d x %d pixels. %s",w,h,
                 b->restricted?"One window only. Full screenshots disabled.":"Shared desktop.");
        say(b,0,status);
    } else if(c.tool==RD_STOP_AGENT){
        b->closing=1;b->since=GetTickCount64();say(b,0,"AI access stopped.");
    } else if(c.tool==RD_MONITORS){
        monitor_list(b);
    } else if(c.tool>=RD_SELECT_MONITOR&&!rd_agent_peer(peer)){
        say(b,1,"Update the remote Windows client for this tool.");
    } else if(b->restricted&&(c.tool==RD_SCREENSHOT||c.tool==RD_OPEN||c.tool==RD_SELECT_MONITOR)){
        say(b,1,"Unavailable in single-window mode.");
    } else if(c.tool==RD_SELECT_MONITOR&&(!b->displays.count||c.x>b->displays.count)){
        say(b,1,"Monitor not available.");
    } else if (!w || !h || (!jpeg&&!b->restricted)) {
        say(b,1,"Wait for the first frame");
    } else if (c.tool==RD_SCREENSHOT) {
        if (!size || size>RD_IMAGE_LIMIT) say(b,1,"Frame too large. Reduce quality.");
        else reply(b,2,jpeg,size);
    } else {
        static uint32_t next;
        uint8_t packet[RD_CALL_LIMIT+4];
        b->ticket=htonl(++next);
        memcpy(packet,&b->ticket,4);
        memcpy(packet+4,data,length);
        if (rd_connection_send(peer,RD_MSG_AI_COMMAND,packet,length+4)) {
            say(b,1,"Connection lost");
            return;
        }
        b->state=RD_PENDING;
        b->since=GetTickCount64();
    }
}
