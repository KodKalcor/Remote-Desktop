#include "rd_scope.h"
#include "rd_design.h"
#include <dwmapi.h>
#include <bcrypt.h>
#include <process.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>

#define PROPERTY L"RemoteDesktop.AgentWindow.v1"
static RECT monitor_bounds(const rd_monitor_info *m){
    return (RECT){m->x,m->y,m->x+m->width,m->y+m->height};
}
static int visible_window(HWND window,RECT screen,DWORD *pid){
    DWORD cloaked=0,affinity=0;
    RECT rect,overlap;
    if(!window||!IsWindowVisible(window)||IsIconic(window)||GetAncestor(window,GA_ROOT)!=window||
       !GetWindowThreadProcessId(window,pid)||!*pid||*pid==GetCurrentProcessId()||
       !GetWindowRect(window,&rect)||!IntersectRect(&overlap,&screen,&rect)||
       (SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)||
       (GetWindowDisplayAffinity(window,&affinity)&&affinity!=WDA_NONE))return 0;
    wchar_t cls[72]={0};
    GetClassNameW(window,cls,72);
    return wcscmp(cls,L"Shell_TrayWnd")&&wcscmp(cls,L"Progman")&&wcscmp(cls,L"WorkerW")&&
           wcscmp(cls,L"Credential Dialog Xaml Host")&&wcscmp(cls,L"RemoteDesktopUI");
}
int rd_scope_valid(const rd_scope *s){
    if(!s->window)return 1;
    DWORD pid=0;
    return s->thread&&GetWindowThreadProcessId(s->window,&pid)==s->thread&&s->process==pid&&
           s->token&&GetPropW(s->window,PROPERTY)==(HANDLE)s->token;
}
void rd_scope_clear(rd_scope *s){
    if(s->window&&rd_scope_valid(s))RemovePropW(s->window,PROPERTY);
    *s=(rd_scope){0};
}
typedef struct {HWND combo;RECT screen;rd_scope *scope;} picker;
static BOOL CALLBACK add_window(HWND w,LPARAM data){
    picker *p=(picker *)data;
    DWORD pid;
    if(!visible_window(w,p->screen,&pid))return TRUE;
    wchar_t title[128]={0};
    if(!GetWindowTextW(w,title,128))return TRUE;
    LRESULT row=SendMessageW(p->combo,CB_ADDSTRING,0,(LPARAM)title);
    if(row>=0){
        SendMessageW(p->combo,CB_SETITEMDATA,row,(LPARAM)w);
        if(w==p->scope->window)SendMessageW(p->combo,CB_SETCURSEL,row,0);
    }
    return row<128;
}
static INT_PTR CALLBACK procedure(HWND w,UINT m,WPARAM a,LPARAM b){
    INT_PTR color=rd_colors(m,a,b,PAPER);if(color)return color;
    picker *p=(picker *)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(m==WM_INITDIALOG){
        p=(picker *)b;SetWindowLongPtrW(w,GWLP_USERDATA,b);rd_brand_window(w);
        rd_textfont(GetDlgItem(w,2230),18,600);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(w,IDCANCEL),RD_SECONDARY,0,PAPER);
        p->combo=GetDlgItem(w,2231);
        SendMessageW(p->combo,CB_ADDSTRING,0,(LPARAM)L"Весь передаваемый экран");
        SendMessageW(p->combo,CB_SETCURSEL,p->scope->window?-1:0,0);
        EnumWindows(add_window,(LPARAM)p);
        return TRUE;
    }
    if(m!=WM_COMMAND||!p)return FALSE;
    if(LOWORD(a)==IDCANCEL){EndDialog(w,IDCANCEL);return TRUE;}
    if(LOWORD(a)!=IDOK)return FALSE;
    int index=(int)SendMessageW(p->combo,CB_GETCURSEL,0,0);
    if(index<0)return TRUE;
    rd_scope next={0};
    if(index){
        next.window=(HWND)SendMessageW(p->combo,CB_GETITEMDATA,index,0);
        if(!visible_window(next.window,p->screen,&next.process))return TRUE;
        next.thread=GetWindowThreadProcessId(next.window,&next.process);
        if(BCryptGenRandom(NULL,(BYTE *)&next.token,sizeof(next.token),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0||
           !next.token||!SetPropW(next.window,PROPERTY,(HANDLE)next.token)){
            MessageBoxW(w,L"Это окно недоступно. Выберите другое.",L"Доступ ИИ",MB_ICONWARNING);return TRUE;
        }
    }
    rd_scope_clear(p->scope);*p->scope=next;
    EndDialog(w,IDOK);return TRUE;
}
int rd_scope_pick(HWND owner,rd_scope *s,const rd_monitor_info *m){
    picker p={.scope=s,.screen=monitor_bounds(m)};
    return DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(116),owner,procedure,(LPARAM)&p)==IDOK;
}
static int in_client(HWND w,POINT pt){
    RECT r;
    if(!GetClientRect(w,&r))return 0;
    MapWindowPoints(w,NULL,(POINT *)&r,2);
    return PtInRect(&r,pt)&&GetAncestor(WindowFromPoint(pt),GA_ROOT)==w;
}
static int focus_allowed(HWND target){
    DWORD thread=GetWindowThreadProcessId(target,NULL);
    GUITHREADINFO info={.cbSize=sizeof(info)};
    if(!thread||!GetGUIThreadInfo(thread,&info)||!info.hwndFocus||
       GetAncestor(info.hwndFocus,GA_ROOT)!=target)return 0;
    wchar_t name[80]={0};GetClassNameW(info.hwndFocus,name,80);
    if((!_wcsicmp(name,L"EDIT")||!_wcsnicmp(name,L"RichEdit",8))&&
        (GetWindowLongPtrW(info.hwndFocus,GWL_STYLE)&ES_PASSWORD))return 0;
    return 1;
}
int rd_scope_permits(const rd_scope *s,const rd_call *call,const rd_monitor_info *m,int w,int h){
    if(!rd_scope_valid(s)||w<2||h<2)return 0;
    HWND foreground=GetForegroundWindow();
    DWORD pid=0;
    if(s->window){
        if(call->tool==RD_OPEN||call->tool==RD_SELECT_MONITOR||call->tool==RD_SCREENSHOT)return 0;
        if(call->tool!=RD_WAIT_WINDOW&&(s->window!=foreground||
           !visible_window(foreground,monitor_bounds(m),&pid)))return 0;
        if(call->tool>=RD_MOVE&&call->tool<=RD_DRAG){
            if(call->tool==RD_DRAG)return 0;
            POINT p={m->x+MulDiv(MulDiv(call->x,65535,w-1),m->width-1,65535),
                     m->y+MulDiv(MulDiv(call->y,65535,h-1),m->height-1,65535)};
            return in_client(s->window,p);
        }
    }
    if(call->tool==RD_TYPE||call->tool==RD_PRESS||call->tool==RD_SHORTCUT)
        return visible_window(foreground,monitor_bounds(m),&pid)&&focus_allowed(foreground);
    if(call->tool>=RD_ACTIVE_WINDOW&&call->tool<=RD_READ_TEXT)
        return visible_window(foreground,monitor_bounds(m),&pid);
    return 1;
}

/* A late UI Automation provider must not hang screen capture. Jobs keep their
 * own memory, never touch a socket and cannot deliver a result after revoke. */
struct rd_inspection {
    volatile LONG refs,cancel,done;
    rd_scope scope;
    HWND target;
    DWORD pid;
    RECT screen;
    rd_call call;
    int w,h,ok;
    uint32_t ticket;
    ULONGLONG deadline;
    char result[RD_TEXT_LIMIT+1];
};
static volatile LONG workers;
static void release_job(rd_inspection *job){
    if(!InterlockedDecrement(&job->refs)){
        SecureZeroMemory(job,sizeof(*job));free(job);
    }
}
static int canceled(rd_inspection *j){
    return InterlockedCompareExchange(&j->cancel,0,0)||GetTickCount64()>=j->deadline||!rd_scope_valid(&j->scope);
}
static int same_target(rd_inspection *j){
    DWORD pid=0;
    return !canceled(j)&&j->target&&GetForegroundWindow()==j->target&&
        (!j->scope.window||j->scope.window==j->target)&&visible_window(j->target,j->screen,&pid)&&pid==j->pid;
}
static int unobstructed(HWND target,RECT area){
    HWND w=target;
    for(int count=0;count<512;count++){
        w=GetWindow(w,GW_HWNDPREV);
        if(!w)return 1;
        DWORD cloaked=0;RECT r,overlap;
        if(!IsWindowVisible(w)||IsIconic(w)||!GetWindowRect(w,&r)||!IntersectRect(&overlap,&area,&r))continue;
        if(SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)continue;
        return 0;
    }
    return 0;
}
static int ocr_window(rd_inspection *j){
    RECT r,bounds;
    if(!same_target(j)||!GetClientRect(j->target,&r))return -1;
    MapWindowPoints(j->target,NULL,(POINT *)&r,2);
    if(!IntersectRect(&bounds,&r,&j->screen)||!unobstructed(j->target,bounds))return -1;
    int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
    if(width<1||height<1||width>4096||height>4096)return -1;
    HDC src=GetDC(j->target);
    if(!src)return -1;
    HDC dst=CreateCompatibleDC(src);
    BITMAPINFO info={0};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    BYTE *data=NULL;
    HBITMAP image=dst?CreateDIBSection(dst,&info,DIB_RGB_COLORS,(void **)&data,NULL,0):NULL;
    HGDIOBJ original=image?SelectObject(dst,image):NULL;
    int ok=original&&data&&BitBlt(dst,0,0,width,height,src,bounds.left-r.left,bounds.top-r.top,SRCCOPY);
    GdiFlush();
    ReleaseDC(j->target,src);
    if(original)SelectObject(dst,original);
    if(dst)DeleteDC(dst);
    int rc=-1;
    if(ok&&same_target(j)&&unobstructed(j->target,bounds)){
        for(int i=0;i<width*height;i++)data[4*i+3]=255;
        rc=rd_ocr_bgra(data,width,height,j->result,sizeof(j->result));
        if(!rc&&!*j->result)strcpy(j->result,"No text recognized.");
    }
    if(data)SecureZeroMemory(data,(size_t)width*height*4);
    if(image)DeleteObject(image);
    return rc;
}
static void wait_title(rd_inspection *j){
    wchar_t search[257];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,j->call.argument,-1,search,257))return;
    ULONGLONG until=GetTickCount64()+(unsigned)j->call.steps;
    while(!canceled(j)){
        wchar_t title[512];
        DWORD pid;
        HWND active=GetForegroundWindow();
        if((!j->scope.window||j->scope.window==active)&&visible_window(active,j->screen,&pid)&&
           GetWindowTextW(active,title,ARRAYSIZE(title))>0&&
           FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,title,-1,search,-1,NULL,NULL,NULL,0)>=0){
            strcpy(j->result,"Foreground window matched.");j->ok=1;return;
        }
        if(GetTickCount64()>=until)break;
        Sleep(80);
    }
    strcpy(j->result,"Window was not active within the requested timeout.");
}
static unsigned __stdcall inspect(void *arg){
    rd_inspection *j=arg;
    if(j->call.tool==RD_WAIT_WINDOW)wait_title(j);
    else if(same_target(j)){
        if(j->call.tool==RD_ACTIVE_WINDOW){
            wchar_t title[512];
            if(GetWindowTextW(j->target,title,ARRAYSIZE(title))&&
               WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,title,-1,j->result,sizeof(j->result),NULL,NULL))j->ok=1;
        }else if(j->call.tool==RD_READ_TEXT){
            j->ok=!ocr_window(j);
            if(!j->ok)strcpy(j->result,"OCR unavailable. Keep a supported window fully visible and check Windows OCR languages.");
        }else{
            j->ok=!rd_visible_labels(j->target,j->pid,j->screen,j->w,j->h,
               j->call.tool==RD_FIND_TEXT?j->call.argument:NULL,&j->cancel,j->result,sizeof(j->result));
        }
    }
    if(!*j->result)strcpy(j->result,"The approved window is no longer available.");
    InterlockedExchange(&j->done,1);
    InterlockedDecrement(&workers);
    release_job(j);return 0;
}
int rd_inspect_begin(rd_inspection **operation,const rd_scope *scope,const rd_call *call,
                     const rd_monitor_info *monitor,int w,int h,uint32_t ticket){
    if(*operation||call->tool<RD_ACTIVE_WINDOW||call->tool>RD_WAIT_WINDOW||
       !rd_scope_permits(scope,call,monitor,w,h))return -1;
    if(InterlockedIncrement(&workers)>2){InterlockedDecrement(&workers);return -1;}
    rd_inspection *j=calloc(1,sizeof(*j));
    if(!j){InterlockedDecrement(&workers);return -1;}
    j->refs=2;j->scope=*scope;j->call=*call;j->ticket=ticket;j->target=GetForegroundWindow();
    GetWindowThreadProcessId(j->target,&j->pid);
    j->screen=monitor_bounds(monitor);j->w=w;j->h=h;j->deadline=GetTickCount64()+11500;
    HANDLE thread=(HANDLE)_beginthreadex(NULL,0,inspect,j,0,NULL);
    if(!thread){InterlockedDecrement(&workers);SecureZeroMemory(j,sizeof(*j));free(j);return -1;}
    CloseHandle(thread);*operation=j;
    return 0;
}
void rd_inspect_cancel(rd_inspection **operation){
    if(!*operation)return;
    InterlockedExchange(&(*operation)->cancel,1);
    release_job(*operation);*operation=NULL;
}
int rd_inspect_result(rd_inspection **operation,rd_connection *peer,unsigned *tool){
    rd_inspection *j=*operation;
    if(!j)return 0;
    int ready=InterlockedCompareExchange(&j->done,0,0)!=0;
    if(!ready&&!canceled(j))return 0;
    int valid=ready&&!canceled(j)&&(j->call.tool==RD_WAIT_WINDOW||same_target(j));
    const char *text=valid?j->result:"Request canceled, expired or active window changed.";
    int success=valid&&j->ok;
    size_t n=strlen(text);
    uint8_t *reply=malloc(n+5);
    int rc=-1;
    if(reply){
        memcpy(reply,&j->ticket,4);
        reply[4]=(uint8_t)success;
        memcpy(reply+5,text,n);
        if(!rd_connection_send(peer,RD_MSG_AGENT_TEXT,reply,(uint32_t)(n+5)))rc=success?1:-1;
        SecureZeroMemory(reply,n+5);free(reply);
    }
    *tool=j->call.tool;
    rd_inspect_cancel(operation);return rc;
}
