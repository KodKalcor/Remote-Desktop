#include "rd_session.h"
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
    if (msg == WM_INITDIALOG) {
        prompt *p = (prompt *)l;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, l);
        SetWindowTextW(hwnd,p->title);
        SetDlgItemTextW(hwnd,1500,p->label);
        SendDlgItemMessageW(hwnd,1201,EM_SETLIMITTEXT,p->capacity-1,0);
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

int rd_exchange_send(HWND owner, rd_connection *peer, rd_message_type type) {
    if (!peer || !peer->authenticated) return -1;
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
    } else if (type==RD_MSG_CHAT) {
        wchar_t text[1025];
        if (!rd_prompt(owner,L"Сообщение",L"Сообщение участнику сеанса",text,1025)) {
            free(utf8);
            return 0;
        }
        n = WideCharToMultiByte(CP_UTF8,0,text,-1,utf8,MAX_TEXT+1,NULL,NULL);
    }
    int rc = n>1 ? rd_connection_send(peer,type,utf8,n-1) : -1;
    free(utf8);
    return rc;
}

int rd_exchange_receive(HWND owner, rd_message_type type, const void *payload, uint32_t size) {
    if (!size) return -1;
    if (size>MAX_TEXT || memchr(payload,0,size)) return -1;
    wchar_t *text = calloc(size+1,sizeof(*text));
    if (!text) return -1;
    int rc = -1;
    if (MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,payload,size,text,size)) {
        if (type==RD_MSG_CHAT && size<=4096) {
            MessageBoxW(owner,text,L"Сообщение от участника",MB_OK | MB_ICONINFORMATION);
            rc = 1;
        } else if (type==RD_MSG_CLIPBOARD) {
            int ok = MessageBoxW(owner,text,L"Скопировать полученный текст в буфер обмена?",
                                 MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION);
            rc = ok!=IDYES ? 0 : rd_clip_set(owner,text)==0 ? 1 : -1;
        }
    }
    free(text);
    return rc;
}
