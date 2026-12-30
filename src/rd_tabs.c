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
HWND rd_tabs_surface(HWND frame){
    return active&&GetParent(active)==frame?active:frame;
}

/* One calculation for drawing, clicks and non-client hit tests. Leave a
   draggable gap even with five sessions at the minimum window width. */
typedef struct {
    int first,span,settings,gear,remember,divider;
} header;
static header header_layout(int width,int n){
    header h={.first=214,.divider=width-3*RD_CAPTION_WIDTH-9};
    h.gear=width<780+60*n?42:135;
    h.settings=h.divider-12-h.gear;
    h.remember=h.settings-146;
    if(h.remember-h.first-90<n*98)h.first=67;
    h.span=min(204,max(48,(h.remember-h.first-90)/n));
    return h;
}
void rd_tabs_layout(rd_ui *u,int width){
    HWND w=u->hwnd,group[TAB_MAX];
    int n=members(root(w),group);
    header h=header_layout(width,n);
    int left=h.first+n*h.span+7;
    bool full=n==1&&left+178<=h.remember;
    HWND add=GetDlgItem(w,H_NEW);
    rd_style(add,full?RD_QUIET:RD_ICON,0xe710,PAPER);
    rd_place(w,H_NEW,left,12,full?144:36,36);
    EnableWindow(add,n<TAB_MAX);
    rd_place(w,H_REMEMBER,h.remember,15,139,30);
    HWND settings=GetDlgItem(w,RD_UI_BTN_SETTINGS);
    bool selected=rd_settings_visible(u);
    /* Preserve the accessible name when the tab only has room for a gear. */
    SetWindowTextW(settings,L"Настройки");
    rd_style(settings,selected?RD_SELECTED:RD_TAB,0xe713,PAPER);
    rd_place(w,RD_UI_BTN_SETTINGS,h.settings,1,h.gear,RD_TITLE_HEIGHT-(selected?1:2));
    rd_caption_layout(u,width);
}
void rd_tabs_paint(rd_ui *u,rd_paint *p){
    HWND group[TAB_MAX];
    int n=members(root(u->hwnd),group);
    header h=header_layout(p->w,n);
    int span=h.span;
    rd_box(p,0,0,p->w+1,RD_TITLE_HEIGHT,0,PAPER,PAPER);
    rd_box(p,0,RD_TITLE_HEIGHT-1,p->w+1,1,0,LINE,LINE);
    rd_logo(p,21,15,30);
    if(h.first>67)rd_label(p,62,0,148,RD_TITLE_HEIGHT,L"Remote Desktop",18,600,INK,0);
    rd_box(p,h.divider,18,1,24,0,LINE,LINE);
    for(int i=0;i<n;i++){
        int x=h.first+i*span,selected=group[i]==u->hwnd&&!rd_settings_visible(u);
        UINT_PTR peer=(UINT_PTR)GetPropW(group[i],L"RD.TabPeer");
        UINT_PTR state=(UINT_PTR)GetPropW(group[i],L"RD.TabState");
        wchar_t label[48];
        if(peer){
            unsigned value=(unsigned)peer-1;
            if(span<150)swprintf(label,48,L"…%03u",value%1000);
            else swprintf(label,48,L"%03u %03u %03u",value/1000000,value/1000%1000,value%1000);
        }else if(span<112)swprintf(label,48,L"№ %d",i+1);
        else if(state==3)wcscpy(label,span<175?L"Входящий":L"Входящий сеанс");
        else if(span>=(i?199:184))wcscpy(label,L"Новое подключение");
        else wcscpy(label,span>=(i?160:145)?L"Подключение":L"Новая");
        if(selected)rd_box(p,x+4,RD_TITLE_HEIGHT-3,span-8,3,1,BRAND,BRAND);
        int left=x+10;
        if(span>=112){
            rd_glyph(p,x+12,22,16,0xe7f4,state>=2?GREEN:selected?BRAND:MUTED);
            left=x+36;
        }
        rd_label(p,left,0,x+span-left-(i?26:9),RD_TITLE_HEIGHT,label,14,600,selected?BRAND:MUTED,0);
        if(i)rd_glyph(p,x+span-21,25,11,0xe711,MUTED);
    }
}
int rd_tabs_hit(HWND surface,int x,int y,int width){
    HWND group[TAB_MAX];
    int n=members(GetAncestor(surface,GA_ROOT),group);
    header h=header_layout(width,n);
    return y>=6&&y<RD_TITLE_HEIGHT&&x>=h.first&&x<h.first+n*h.span;
}
int rd_tabs_click(rd_ui *u,int x,int y,int width){
    HWND group[TAB_MAX],frame=root(u->hwnd);
    int n=members(frame,group);
    header h=header_layout(width,n);
    if(y<6||y>=RD_TITLE_HEIGHT||x<h.first||x>=h.first+n*h.span)return 0;
    int index=(x-h.first)/h.span;
    if(index&&(x-h.first)%h.span>=h.span-26)PostMessageW(group[index],WM_CLOSE,0,0);
    else if(group[index]==u->hwnd&&rd_settings_visible(u))rd_settings_toggle(u);
    else PostMessageW(frame,RD_TAB_SWITCH,(WPARAM)group[index],0);
    return 1;
}
void rd_tabs_reload(HWND w){
    HWND group[TAB_MAX];int n=members(root(w),group);
    for(int i=0;i<n;i++)if(group[i]!=w)PostMessageW(group[i],RD_TAB_BOOK,0,0);
}
