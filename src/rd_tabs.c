/* Each tab has its own transport, decoder and input state. Every session uses
 * a real child window in a single frame. No passwords travel between tabs. */
#define UNICODE
#include "rd_window.h"
#include <stdio.h>
#include <wchar.h>
#include <windowsx.h>
#define TAB_MAX 5
#define CLASS L"RemoteDesktopUI"
static HWND parent,active;
static int local;
static HWND root(HWND w){return parent?parent:w;}
static int same_app(HWND w){
    wchar_t current[MAX_PATH],other[MAX_PATH],cls[48];
    DWORD size=MAX_PATH,pid=0;
    if(!GetClassNameW(w,cls,48)||wcscmp(cls,CLASS)||!GetWindowThreadProcessId(w,&pid))return 0;
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!p)return 0;
    int ok=QueryFullProcessImageNameW(p,0,other,&size)&&GetModuleFileNameW(NULL,current,MAX_PATH)&&
           !_wcsicmp(other,current);
    CloseHandle(p);return ok;
}
int rd_tabs_configure(HWND owner,int loopback){
    local=loopback;
    if(owner&&(!same_app(owner)||!GetPropW(owner,L"RD.TabRoot")||GetAncestor(owner,GA_ROOT)!=owner))return 0;
    parent=owner;
    return 1;
}
HWND rd_tabs_parent(void){return parent;}
static int members(HWND frame,HWND group[TAB_MAX]){
    int count=1;group[0]=frame;
    HWND child=NULL;
    while(count<TAB_MAX&&(child=FindWindowExW(frame,child,CLASS,NULL))){
        UINT_PTR rank=(UINT_PTR)GetPropW(child,L"RD.TabRank");
        if(!rank)continue;
        int pos=count++;
        while(pos>1&&rank<(UINT_PTR)GetPropW(group[pos-1],L"RD.TabRank")){
            group[pos]=group[pos-1];pos--;
        }
        group[pos]=child;
    }
    return count;
}
static void refresh(HWND frame){
    HWND group[TAB_MAX];int n=members(frame,group);
    for(int i=0;i<n;i++)PostMessageW(group[i],RD_TAB_REFRESH,0,0);
}
static void fit(HWND frame,HWND child){
    RECT r;GetClientRect(frame,&r);
    if(r.right&&r.bottom)
        SetWindowPos(child,HWND_TOP,0,0,r.right,r.bottom,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_ASYNCWINDOWPOS);
}
void rd_tabs_resize(HWND frame){
    if(!parent&&active&&GetParent(active)==frame)fit(frame,active);
}
int rd_tabs_busy(HWND frame){
    return !parent&&FindWindowExW(frame,NULL,CLASS,NULL)!=NULL;
}
void rd_tabs_activate(HWND frame,HWND target){
    if(parent||(!IsWindow(frame)))return;
    if(target!=frame&&(GetParent(target)!=frame||!GetPropW(target,L"RD.TabRank")||!same_app(target)))return;
    if(active&&active!=target&&GetParent(active)==frame)ShowWindowAsync(active,SW_HIDE);
    active=target==frame?NULL:target;
    if(active)fit(frame,active);
    PostMessageW(target,RD_TAB_FOCUS,0,0);
    refresh(frame);
}
void rd_tabs_init(rd_ui *u){
    if(parent)PostMessageW(parent,RD_TAB_ATTACH,(WPARAM)u->hwnd,0);
    else SetPropW(u->hwnd,L"RD.TabRoot",(HANDLE)1);
}
void rd_tabs_attach(HWND frame,HWND child){
    HWND group[TAB_MAX];
    if(parent||GetParent(child)!=frame||!same_app(child)||GetPropW(child,L"RD.TabRank"))return;
    if(members(frame,group)>=TAB_MAX){PostMessageW(child,WM_CLOSE,0,0);return;}
    SetPropW(child,L"RD.TabRank",(HANDLE)(UINT_PTR)(GetTickCount64()+1));
    rd_tabs_activate(frame,child);
}
void rd_tabs_destroy(HWND w){
    RemovePropW(w,L"RD.TabRoot");RemovePropW(w,L"RD.TabRank");
    RemovePropW(w,L"RD.TabPeer");RemovePropW(w,L"RD.TabState");
    if(parent)PostMessageW(parent,RD_TAB_DETACH,(WPARAM)w,0);
}
void rd_tabs_detach(HWND frame,HWND child){
    if(parent)return;
    if(child==active||!IsWindow(active))rd_tabs_activate(frame,frame);
    else refresh(frame);
}
int rd_tabs_close_current(HWND w){
    if(parent||!active||GetParent(active)!=w)return 0;
    PostMessageW(active,WM_CLOSE,0,0);return 1;
}
void rd_tabs_changed(rd_ui *u){
    wchar_t id[12]={0};int n=0;
    if(u->state!=RD_UI_STATE_DISCONNECTED&&u->state!=RD_UI_STATE_ERROR){
        for(const wchar_t *p=u->target;*p&&n<9;p++)if(*p>=L'0'&&*p<=L'9')id[n++]=*p;
    }
    if(n==9)SetPropW(u->hwnd,L"RD.TabPeer",(HANDLE)(UINT_PTR)(wcstoul(id,NULL,10)+1));
    else RemovePropW(u->hwnd,L"RD.TabPeer");
    SetPropW(u->hwnd,L"RD.TabState",(HANDLE)(UINT_PTR)(u->sharing?3:u->state==RD_UI_STATE_CONNECTED?2:1));
    if(u->sharing&&!parent)rd_tabs_activate(u->hwnd,u->hwnd);
    refresh(root(u->hwnd));
}
int rd_tabs_online(HWND w,const char *id){
    HWND group[TAB_MAX];
    int n=members(root(w),group);
    UINT_PTR peer=strtoul(id,NULL,10)+1;
    for(int i=0;i<n;i++)
        if((UINT_PTR)GetPropW(group[i],L"RD.TabPeer")==peer&&
           (UINT_PTR)GetPropW(group[i],L"RD.TabState")==2)return 1;
    return 0;
}
void rd_tabs_new(rd_ui *u){
    wchar_t file[MAX_PATH],cmd[512];HWND group[TAB_MAX];
    HWND frame=root(u->hwnd);
    if(members(frame,group)>=TAB_MAX){rd_ui_status(u,L"Можно открыть до пяти вкладок.");return;}
    DWORD n=GetModuleFileNameW(NULL,file,MAX_PATH);
    if(!n||n>=MAX_PATH)return;
    swprintf(cmd,512,L"\"%ls\" --outgoing --tab %llu%ls",file,(unsigned long long)(UINT_PTR)frame,local?L" --loopback":L"");
    STARTUPINFOW si={.cb=sizeof(si)};PROCESS_INFORMATION pi={0};
    if(CreateProcessW(file,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)){
        CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    }else rd_ui_status(u,L"Не удалось открыть вкладку.");
}
static int tab_width(int width,int n,int home){
    return min(202,max(62,(width-186-(home?315:48)-42)/n));
}
void rd_tabs_layout(rd_ui *u,int w,int home){
    HWND group[TAB_MAX];int n=members(root(u->hwnd),group);
    int left=187+n*tab_width(w,n,home)+5,full=n==1&&home&&left+146<w-305;
    if(rd_settings_visible(u)){
        rd_place(u->hwnd,RD_UI_BTN_SETTINGS,left,3,155,34);
        left+=161;
        full=0;
    }
    HWND b=GetDlgItem(u->hwnd,H_NEW);
    SetWindowTextW(b,full?L"Новая вкладка":L"");
    rd_place(u->hwnd,H_NEW,left,3,full?141:32,31);
    EnableWindow(b,n<TAB_MAX);
}
void rd_tabs_paint(rd_ui *u,rd_paint *p,int home){
    HWND group[TAB_MAX];int n=members(root(u->hwnd),group);
    int span=tab_width(p->w,n,home);
    for(int i=0;i<n;i++){
        int x=187+i*span,selected=group[i]==u->hwnd&&!rd_settings_visible(u);
        UINT_PTR peer=(UINT_PTR)GetPropW(group[i],L"RD.TabPeer");
        UINT_PTR state=(UINT_PTR)GetPropW(group[i],L"RD.TabState");
        wchar_t label[48];
        if(peer){
            unsigned value=(unsigned)peer-1;
            if(span<132)swprintf(label,48,L"…%03u",value%1000);
            else swprintf(label,48,L"%03u %03u %03u",value/1000000,value/1000%1000,value%1000);
        }else wcscpy(label,state==3?L"Входящий сеанс":span>=176?L"Новое подключение":L"Новая");
        if(selected){
            rd_box(p,x,4,span-3,34,6,PAPER,LINE);
            rd_box(p,x+7,35,span-17,3,1,BRAND,BRAND);
        }
        int left=x+9;
        if(span>=112){
            rd_glyph(p,x+10,13,16,0xe7f4,state>=2?GREEN:selected?BRAND:MUTED);
            left=x+32;
        }
        rd_label(p,left,4,x+span-left-(i?26:9),32,label,14,selected?600:400,selected?INK:MUTED,0);
        if(i)rd_glyph(p,x+span-21,15,11,0xe711,MUTED);
    }
}
int rd_tabs_click(rd_ui *u,int x,int y,int width,int home){
    if(y<3||y>38||x<187)return 0;
    HWND group[TAB_MAX],frame=root(u->hwnd);
    int n=members(frame,group),span=tab_width(width,n,home),index=(x-187)/span;
    if(index>=n)return 0;
    if(index&&(x-187)%span>=span-26)PostMessageW(group[index],WM_CLOSE,0,0);
    else if(group[index]==u->hwnd&&rd_settings_visible(u))rd_settings_toggle(u);
    else PostMessageW(frame,RD_TAB_SWITCH,(WPARAM)group[index],0);
    return 1;
}
void rd_tabs_reload(HWND w){
    HWND group[TAB_MAX];int n=members(root(w),group);
    for(int i=0;i<n;i++)if(group[i]!=w)PostMessageW(group[i],RD_TAB_BOOK,0,0);
}
