/* Keep the Win32 frame styles for snapping, the system menu and keyboard
 * shortcuts. The first client row replaces the non-client title bar. */
#ifndef UNICODE
#define UNICODE
#endif
#include "rd_window.h"
#include <windowsx.h>

static int button_id(int hit) {
    return hit==HTMINBUTTON?H_MINIMIZE:hit==HTMAXBUTTON?H_MAXIMIZE:hit==HTCLOSE?H_CLOSE:0;
}

void rd_caption_init(rd_ui *u,HWND tips) {
    HWND w=u->hwnd;
    static const wchar_t *names[]={L"Свернуть",L"Развернуть",L"Закрыть"};
    for(int id=H_MINIMIZE;id<=H_CLOSE;id++){
        /* Real buttons keep names and invoke actions for accessibility tools. */
        CreateWindowExW(0,L"BUTTON",names[id-H_MINIMIZE],WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
            0,0,0,0,w,(HMENU)(INT_PTR)id,u->hinstance,NULL);
    }
    const int ids[]={H_NEW,RD_UI_BTN_SETTINGS};
    const wchar_t *labels[]={L"Новая вкладка",L"Настройки"};
    for(size_t i=0;i<ARRAYSIZE(ids);i++){
        TOOLINFOW t={.cbSize=sizeof(t),.uFlags=TTF_IDISHWND|TTF_SUBCLASS,
            .hwnd=w,.uId=(UINT_PTR)GetDlgItem(w,ids[i]),.lpszText=(LPWSTR)labels[i]};
        SendMessageW(tips,TTM_ADDTOOLW,0,(LPARAM)&t);
    }
    if(!rd_tabs_parent())SetWindowPos(w,NULL,0,0,0,0,
        SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
}

void rd_caption_layout(rd_ui *u,int width) {
    HWND w=u->hwnd,frame=GetAncestor(w,GA_ROOT);
    bool full=(GetWindowLongPtrW(frame,GWL_STYLE)&WS_POPUP)!=0;
    bool restore=full||IsZoomed(frame);
    SetWindowTextW(GetDlgItem(w,H_MAXIMIZE),full?L"Выйти из полноэкранного режима":
                   restore?L"Восстановить":L"Развернуть");
    const wchar_t icons[]={0xe921,restore?0xe923:0xe922,0xe8bb};
    for(int id=H_MINIMIZE;id<=H_CLOSE;id++){
        rd_place(w,id,width-(H_CLOSE-id+1)*RD_CAPTION_WIDTH,0,RD_CAPTION_WIDTH,RD_TITLE_HEIGHT-1);
        rd_style(GetDlgItem(w,id),RD_CAPTION,icons[id-H_MINIMIZE],PAPER);
    }
}

static int hit_test(HWND frame,LPARAM lp) {
    POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    ScreenToClient(frame,&pt);
    RECT r;GetClientRect(frame,&r);
    if(!PtInRect(&r,pt))return HTNOWHERE;
    bool full=(GetWindowLongPtrW(frame,GWL_STYLE)&WS_POPUP)!=0;
    int border=rd_px(frame,6),corner=rd_px(frame,10);
    if(!full&&!IsZoomed(frame)){
        if(pt.y<border)return pt.x<corner?HTTOPLEFT:pt.x>=r.right-corner?HTTOPRIGHT:HTTOP;
        if(pt.y>=r.bottom-border)return pt.x<corner?HTBOTTOMLEFT:pt.x>=r.right-corner?HTBOTTOMRIGHT:HTBOTTOM;
        if(pt.x<border)return HTLEFT;
        if(pt.x>=r.right-border)return HTRIGHT;
    }
    if(pt.y>=rd_px(frame,RD_TITLE_HEIGHT))return HTCLIENT;
    int width=rd_units(frame,r.right);
    if(pt.x>=rd_px(frame,width-RD_CAPTION_WIDTH))return HTCLOSE;
    if(pt.x>=rd_px(frame,width-2*RD_CAPTION_WIDTH))return HTMAXBUTTON;
    if(pt.x>=rd_px(frame,width-3*RD_CAPTION_WIDTH))return HTMINBUTTON;
    if(full)return HTCLIENT;
    /* A tab may be owned by another UI thread. Query only HWND geometry,
       never wait on the tab's message loop while the user moves the frame. */
    HWND page=rd_tabs_surface(frame);
    HWND child=ChildWindowFromPointEx(page,pt,CWP_SKIPINVISIBLE|CWP_SKIPTRANSPARENT);
    if(child&&child!=page)return HTCLIENT;
    int x=rd_units(frame,pt.x),y=rd_units(frame,pt.y);
    if(rd_tabs_hit(page,x,y,width))return HTCLIENT;
    if(x>=19&&x<52&&y>=14&&y<46)return HTSYSMENU;
    return HTCAPTION;
}

static void highlight(rd_ui *u,int hit) {
    int id=button_id(hit);
    HWND button=id?GetDlgItem(rd_tabs_surface(u->hwnd),id):NULL;
    if(u->caption_down&&hit!=u->caption_down)button=NULL;
    if(button!=u->caption_hot){
        HWND previous=u->caption_hot;
        if(previous&&IsWindow(previous)){
            RemovePropW(previous,L"RD.CaptionState");
            InvalidateRect(previous,NULL,FALSE);
        }
        u->caption_hot=button;
    }
    if(button){
        HANDLE state=(HANDLE)(INT_PTR)(u->caption_down?2:1);
        if(GetPropW(button,L"RD.CaptionState")!=state){
            SetPropW(button,L"RD.CaptionState",state);
            InvalidateRect(button,NULL,FALSE);
        }
    }
}

static void invoke(HWND frame,int id) {
    if(id==H_MAXIMIZE&&(GetWindowLongPtrW(frame,GWL_STYLE)&WS_POPUP)){
        PostMessageW(frame,WM_SYSCOMMAND,SC_RESTORE,0);
        return;
    }
    WPARAM command=id==H_MINIMIZE?SC_MINIMIZE:id==H_CLOSE?SC_CLOSE:
                    IsZoomed(frame)?SC_RESTORE:SC_MAXIMIZE;
    PostMessageW(frame,WM_SYSCOMMAND,command,0);
}

bool rd_caption_message(rd_ui *u,UINT msg,WPARAM wp,LPARAM lp,LRESULT *result) {
    HWND w=u->hwnd;
    *result=0;
    if(msg==WM_COMMAND&&LOWORD(wp)>=H_MINIMIZE&&LOWORD(wp)<=H_CLOSE&&HIWORD(wp)==BN_CLICKED){
        invoke(GetAncestor(w,GA_ROOT),LOWORD(wp));return true;
    }
    if(rd_tabs_parent())return false;
    switch(msg){
    case WM_NCHITTEST:
        *result=hit_test(w,lp);return true;
    case WM_NCACTIVATE:
        *result=DefWindowProcW(w,msg,wp,-1);return true;
    case WM_NCMOUSEMOVE:
        if(!u->caption_down){
            highlight(u,(int)wp);
            if(button_id((int)wp)){
                TRACKMOUSEEVENT t={sizeof(t),TME_NONCLIENT|TME_LEAVE,w,0};
                TrackMouseEvent(&t);
            }
        }
        break;
    case WM_NCMOUSELEAVE:
        if(!u->caption_down)highlight(u,0);
        break;
    case WM_NCLBUTTONDOWN:case WM_NCLBUTTONDBLCLK:
        if(!button_id((int)wp))break;
        SetCapture(w);
        if(GetCapture()==w){u->caption_down=(int)wp;highlight(u,(int)wp);}
        return true;
    case WM_MOUSEMOVE:case WM_LBUTTONUP:
        if(!u->caption_down)break;
        POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ClientToScreen(w,&pt);
        int hit=hit_test(w,MAKELPARAM(pt.x,pt.y));
        if(msg==WM_MOUSEMOVE){highlight(u,hit);return true;}
        int down=u->caption_down;
        u->caption_down=0;highlight(u,0);
        if(GetCapture()==w)ReleaseCapture();
        if(hit==down)invoke(w,button_id(hit));
        return true;
    case WM_CANCELMODE:case WM_CAPTURECHANGED:case WM_DESTROY:case WM_SIZE:
        if(u->caption_down&&GetCapture()==w)ReleaseCapture();
        u->caption_down=0;highlight(u,0);
        break;
    }
    return false;
}
