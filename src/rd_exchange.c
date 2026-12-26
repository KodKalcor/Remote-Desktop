#include "rd_session.h"
#include <commdlg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_FILE (8u * 1024u * 1024u)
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

static int file_send(HWND owner, rd_connection *peer) {
    wchar_t path[MAX_PATH] = {0};
    OPENFILENAMEW dialog = {.lStructSize=sizeof(dialog), .hwndOwner=owner,
        .lpstrTitle=L"Отправить файл до 8 МиБ", .lpstrFile=path, .nMaxFile=MAX_PATH,
        .Flags=OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST};
    if (!GetOpenFileNameW(&dialog)) return 0;
    HANDLE h = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    LARGE_INTEGER size;
    char name[1024];
    int n = WideCharToMultiByte(CP_UTF8,0,path+dialog.nFileOffset,-1,name,sizeof(name),NULL,NULL);
    int rc = -1;
    if (n > 1 && GetFileType(h)==FILE_TYPE_DISK && GetFileSizeEx(h,&size) &&
        size.QuadPart >= 0 && size.QuadPart <= MAX_FILE) {
        uint8_t *buf = malloc(n+size.LowPart);
        if (buf) {
            DWORD read = 0;
            memcpy(buf,name,n);
            if (ReadFile(h,buf+n,size.LowPart,&read,NULL) && read == size.LowPart)
                rc = rd_connection_send(peer,RD_MSG_FILE_TRANSFER,buf,n+read);
            free(buf);
        }
    }
    CloseHandle(h);
    return rc;
}

static int file_receive(HWND owner, const char *buf, uint32_t size) {
    const char *end = memchr(buf,0,size);
    if (!end || end==buf || end-buf>=1024) return -1;
    int n = (int)(end-buf);
    DWORD bytes = size-n-1;
    wchar_t path[MAX_PATH] = {0};
    if (bytes > MAX_FILE || !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,buf,n,path,MAX_PATH-1) ||
        wcspbrk(path,L"<>:\"/\\|?*") || path[0]=='.') return -1;
    for (wchar_t *c=path; *c; ++c)
        if (*c<32 || (*c>=0x202a && *c<=0x202e) || (*c>=0x2066 && *c<=0x2069)) return -1;
    wchar_t title[128];
    swprintf(title,128,L"Получен файл (%lu байт). Сохранить под новым именем",bytes);
    OPENFILENAMEW dialog = {.lStructSize=sizeof(dialog), .hwndOwner=owner, .lpstrTitle=title,
        .lpstrFile=path, .nMaxFile=MAX_PATH, .Flags=OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST};
    if (!GetSaveFileNameW(&dialog)) return 0;
    HANDLE h = CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    DWORD written = 0;
    int ok = WriteFile(h,end+1,bytes,&written,NULL) && written==bytes;
    CloseHandle(h);
    if (!ok) DeleteFileW(path);
    return ok ? 1 : -1;
}

int rd_exchange_send(HWND owner, rd_connection *peer, rd_message_type type) {
    if (!peer || !peer->authenticated) return -1;
    if (type==RD_MSG_FILE_TRANSFER) return file_send(owner,peer);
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
    if (type==RD_MSG_FILE_TRANSFER) return file_receive(owner,payload,size);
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
