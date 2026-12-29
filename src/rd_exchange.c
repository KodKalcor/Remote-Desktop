#include "rd_design.h"
#include "rd_local.h"
#include <commdlg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_TEXT 65536
typedef struct prompt {
    const wchar_t *title, *label;
    wchar_t *text;
    int capacity;
} prompt;

static INT_PTR CALLBACK prompt_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    INT_PTR color=rd_colors(msg,w,l,PAPER);
    if(color)return color;
    if (msg == WM_INITDIALOG) {
        rd_brand_window(hwnd);
        rd_style(GetDlgItem(hwnd,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(hwnd,IDCANCEL),RD_SECONDARY,0,PAPER);
        rd_textfont(GetDlgItem(hwnd,1500),17,600);
        prompt *p = (prompt *)l;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, l);
        SetWindowTextW(hwnd,p->title);
        SetDlgItemTextW(hwnd,1500,p->label);
        SendDlgItemMessageW(hwnd,1201,EM_SETLIMITTEXT,p->capacity-1,0);
        SetDlgItemTextW(hwnd,1201,p->text);
        SendDlgItemMessageW(hwnd,1201,EM_SETSEL,0,-1);
        SetFocus(GetDlgItem(hwnd,1201));
        return FALSE;
    }
    if (msg == WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL)) {
        prompt *p = (prompt *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
        if (LOWORD(w)==IDOK && !GetDlgItemTextW(hwnd,1201,p->text,p->capacity)) return TRUE;
        EndDialog(hwnd,LOWORD(w));
        return TRUE;
    }
    return FALSE;
}

int rd_prompt(HWND owner, const wchar_t *title, const wchar_t *label, wchar_t *text, int capacity) {
    prompt p = {title, label, text, capacity};
    return DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(104), owner,
                           prompt_proc, (LPARAM)&p) == IDOK;
}

int rd_clip_set(HWND owner, const wchar_t *text) {
    size_t bytes = (wcslen(text)+1)*sizeof(*text);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE,bytes);
    if (!h) return -1;
    void *p = GlobalLock(h);
    if (p) {
        memcpy(p,text,bytes);
        GlobalUnlock(h);
        if (OpenClipboard(owner)) {
            int ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,h);
            CloseClipboard();
            if (ok) return 0;
        }
    }
    GlobalFree(h);
    return -1;
}


static HWND chat;
static rd_connection *chat_peer;
static int docked;
static void append_line(const wchar_t *author,const wchar_t *line) {
    HWND h=GetDlgItem(chat,1401);
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t entry[1110];
    swprintf(entry,1110,L"%ls   ·   %02u:%02u\r\n%.1024ls\r\n\r\n",author,now.wHour,now.wMinute,line);
    if(GetWindowTextLengthW(h)>60000) {
        SendMessageW(h,EM_SETSEL,0,12000);
        SendMessageW(h,EM_REPLACESEL,0,(LPARAM)L"");
    }
    SendMessageW(h,EM_SETSEL,(WPARAM)-1,-1);
    int end=GetWindowTextLengthW(h);
    SendMessageW(h,EM_SETSEL,end,end);
    SendMessageW(h,EM_REPLACESEL,0,(LPARAM)entry);
    SendMessageW(h,EM_SCROLLCARET,0,0);
}
static void chat_layout(HWND w) {
    RECT rc;
    GetClientRect(w,&rc);
    int x=rd_units(w,rc.right),y=rd_units(w,rc.bottom);
    rd_place(w,1401,19,47,x-38,y-128);
    rd_place(w,1402,28,y-46,x-198,25);
    rd_place(w,IDOK,x-142,y-54,123,40);
    InvalidateRect(w,NULL,FALSE);
}
static INT_PTR CALLBACK chat_proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    if(m==WM_INITDIALOG) {
        rd_brand_window(w);
        rd_edit(GetDlgItem(w,1402),L"Сообщение",1024);
        rd_textfont(GetDlgItem(w,1401),15,400);
        SendDlgItemMessageW(w,1401,EM_SETLIMITTEXT,65535,0);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0xe724,PAPER);
        chat_layout(w);
        return TRUE;
    }
    if(m==WM_GETMINMAXINFO) {
        ((MINMAXINFO*)b)->ptMinTrackSize=(POINT){rd_px(w,395),rd_px(w,300)};
        return TRUE;
    }
    if(m==WM_SIZE)chat_layout(w);
    if(m==WM_ERASEBKGND)return TRUE;
    if(m==WM_PAINT) {
        rd_paint p;
        rd_begin(&p,w);
        rd_box(&p,0,0,p.w+1,p.h+1,0,PAPER,PAPER);
        rd_label(&p,19,7,p.w-38,33,L"Чат сеанса",19,600,INK,0);
        rd_field(&p,1402,18,p.h-54,p.w-171,40);
        rd_end(&p);
        return TRUE;
    }
    INT_PTR color=rd_colors(m,a,b,PAPER);
    if(color)return color;
    if(m==WM_CLOSE || (m==WM_COMMAND&&LOWORD(a)==IDCANCEL)) {
        if(docked)return TRUE;
        ShowWindow(w,SW_HIDE);
        return TRUE;
    }
    if(m==WM_COMMAND&&LOWORD(a)==IDOK) {
        wchar_t line[1025];
        int n=GetDlgItemTextW(w,1402,line,1025);
        if(n) {
            char bytes[4096];
            int len=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,line,n,bytes,sizeof(bytes),NULL,NULL);
            if(!chat_peer||!chat_peer->authenticated||!len||rd_connection_send(chat_peer,RD_MSG_CHAT,bytes,len))
                append_line(L"Сеанс",L"Не удалось отправить сообщение.");
            else {
                append_line(L"Вы",line);
                SetDlgItemTextW(w,1402,L"");
            }
        }
        SetFocus(GetDlgItem(w,1402));
        return TRUE;
    }
    return FALSE;
}
void rd_chat_close(void) {
    if(chat)DestroyWindow(chat);
    chat=NULL;
    docked=0;
    chat_peer=NULL;
}
int rd_chat_route(MSG *msg) {
    return chat&&IsWindowVisible(chat)&&IsDialogMessageW(chat,msg);
}
HWND rd_chat_dock(HWND parent,rd_connection *peer) {
    if(!peer || !peer->authenticated)return NULL;
    if(!chat) {
        chat=CreateDialogParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(106),parent,chat_proc,0);
        if(!chat)return NULL;
        SetWindowLongPtrW(chat,GWL_STYLE,WS_CHILD|WS_CLIPCHILDREN|DS_CONTROL);
        SetWindowLongPtrW(chat,GWL_EXSTYLE,WS_EX_CONTROLPARENT);
        SetParent(chat,parent);
        SetWindowLongPtrW(chat,GWLP_ID,1126);
        SetWindowPos(chat,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
        chat_peer=peer;
        docked=1;
        append_line(L"Система",L"Сеанс начат");
    }
    return chat;
}
static int show_chat(HWND owner,rd_connection *peer,const wchar_t *line) {
    if(!chat) {
        chat=CreateDialogParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(106),owner,chat_proc,0);
        if(!chat)return -1;
        RECT r,area;
        GetWindowRect(owner,&r);
        GetWindowRect(chat,&area);
        MONITORINFO mi={.cbSize=sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi);
        int x=min(r.right+8,mi.rcWork.right-(area.right-area.left));
        int y=min(r.top+44,mi.rcWork.bottom-(area.bottom-area.top));
        SetWindowPos(chat,NULL,max(x,mi.rcWork.left),max(y,mi.rcWork.top),0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
        chat_peer=peer;
    }
    if(docked) {
        if(line)append_line(L"Собеседник",line);
        else SetFocus(GetDlgItem(chat,1402));
        return 0;
    }
    if(line) {
        append_line(L"Собеседник",line);
        ShowWindow(chat,SW_SHOWNOACTIVATE);
        FlashWindow(chat,TRUE);
    } else {
        ShowWindow(chat,SW_SHOWNORMAL);
        SetForegroundWindow(chat);
        SetFocus(GetDlgItem(chat,1402));
    }
    return 0;
}

int rd_exchange_send(HWND owner, rd_connection *peer, rd_message_type type) {
    if (!peer || !peer->authenticated) return -1;
    if(type==RD_MSG_CHAT)return show_chat(owner,peer,NULL);
    if(type==RD_MSG_CLIPBOARD&&!rd_desktop_flag(L"clipboard",1))return -1;
    char *utf8 = malloc(MAX_TEXT+1);
    if (!utf8) return -1;
    int n = 0;
    if (type == RD_MSG_CLIPBOARD && OpenClipboard(owner)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        const wchar_t *text = h ? GlobalLock(h) : NULL;
        if (text) {
            size_t length = GlobalSize(h)/sizeof(*text);
            if (length && length<=MAX_TEXT+1 && wmemchr(text,0,length))
                n = WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,utf8,MAX_TEXT+1,NULL,NULL);
            GlobalUnlock(h);
        }
        CloseClipboard();
    }
    int rc = n>1 ? rd_connection_send(peer,type,utf8,n-1) : -1;
    free(utf8);
    return rc;
}

int rd_exchange_receive(HWND owner, rd_connection *peer, rd_message_type type, const void *payload, uint32_t size) {
    if(type==RD_MSG_CLIPBOARD&&!rd_desktop_flag(L"clipboard",1))return 0;
    if (!size) return -1;
    if (size>MAX_TEXT || memchr(payload,0,size)) return -1;
    wchar_t *text = calloc(size+1,sizeof(*text));
    if (!text) return -1;
    int rc = -1;
    if (MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,payload,size,text,size)) {
        if (type==RD_MSG_CHAT && size<=4096) {
            rc = show_chat(owner,peer,text);
        } else if (type==RD_MSG_CLIPBOARD) {
            int ok = MessageBoxW(owner,text,L"Скопировать полученный текст в буфер обмена?",
                                 MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION);
            rc = ok!=IDYES ? 0 : rd_clip_set(owner,text)==0 ? 1 : -1;
        }
    }
    free(text);
    return rc;
}
