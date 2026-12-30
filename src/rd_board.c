/* Split file view. Directory enumeration is local. Nothing is disclosed until
 * its owner sends an offer. The receiver must choose the save path. */
#ifndef UNICODE
#define UNICODE
#endif
#include "rd_board.h"
#include "rd_ui.h"
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
#include <uxtheme.h>

static struct {
    int shown,history;
    wchar_t folder[MAX_PATH];
    unsigned char offer[8+4*MAX_PATH];
    unsigned bytes;
} board;

static void column(HWND list,int index,const wchar_t *title) {
    LVCOLUMNW c={.mask=LVCF_WIDTH|LVCF_TEXT,.cx=100,.pszText=(LPWSTR)title};
    ListView_InsertColumn(list,index,&c);
}
static int add_file(HWND list,const wchar_t *name,uint64_t size,const wchar_t *state) {
    LVITEMW item={.mask=LVIF_TEXT,.iItem=ListView_GetItemCount(list),.pszText=(LPWSTR)name};
    int i=ListView_InsertItem(list,&item);
    if(i<0)return -1;
    wchar_t value[40];
    if(size>=1048576)swprintf(value,40,L"%.1f МБ",size/1048576.);
    else if(size>=1024)swprintf(value,40,L"%.1f КБ",size/1024.);
    else swprintf(value,40,L"%llu Б",(unsigned long long)size);
    ListView_SetItemText(list,i,1,value);
    ListView_SetItemText(list,i,2,(LPWSTR)state);
    return i;
}
void rd_board_create(HWND window) {
    for(int id=BOARD_LEFT;id<=BOARD_RIGHT;id++){
        HWND list=CreateWindowExW(0,WC_LISTVIEWW,L"",WS_CHILD|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER,
            0,0,0,0,window,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        SetWindowTheme(list,L"Explorer",NULL);
        rd_textfont(list,15,400);
        column(list,0,L"Имя");column(list,1,L"Размер");column(list,2,id==BOARD_LEFT?L"Изменён":L"Состояние");
    }
    rd_button(window,BOARD_SEND_FOLDER,L"Папка в ZIP",RD_SECONDARY,0xe8b7);
    rd_button(window,BOARD_FOLDER,L"Выбрать папку",RD_SECONDARY,0xe8b7);
    rd_button(window,BOARD_ACCEPT,L"Скачать",RD_PRIMARY,0xe896);
    rd_button(window,BOARD_DECLINE,L"Отклонить",RD_QUIET,0xe711);
    rd_button(window,BOARD_BACK,L"К экрану",RD_SECONDARY,0xe7f4);
    rd_button(window,BOARD_REFRESH,L"",RD_QUIET,0xe72c);
}
static void pending(HWND owner) {
    EnableWindow(GetDlgItem(owner,BOARD_ACCEPT),!!board.bytes);
    EnableWindow(GetDlgItem(owner,BOARD_DECLINE),!!board.bytes);
    EnableWindow(GetDlgItem(owner,RD_UI_BTN_OFFER),!board.bytes);
    EnableWindow(GetDlgItem(owner,BOARD_SEND_FOLDER),!board.bytes);
}
void rd_board_layout(HWND owner,int active,int only,int w,int h) {
    board.shown=active;
    for(int i=BOARD_LEFT;i<=BOARD_SEND_FOLDER;i++)
        ShowWindow(GetDlgItem(owner,i),active&&(i!=BOARD_BACK||!only)?SW_SHOWNA:SW_HIDE);
    ShowWindow(GetDlgItem(owner,RD_UI_BTN_OFFER),active?SW_SHOWNA:SW_HIDE);
    if(!active)return;
    int half=w/2,top=RD_VIEW_TOP;
    rd_place(owner,BOARD_SEND_FOLDER,half-164,top+6,148,34);
    rd_place(owner,BOARD_FOLDER,14,top+48,159,34);
    rd_place(owner,BOARD_REFRESH,177,top+48,36,34);
    rd_place(owner,RD_UI_BTN_OFFER,half-199,top+48,183,34);
    rd_place(owner,BOARD_ACCEPT,half+16,top+48,122,34);
    rd_place(owner,BOARD_DECLINE,half+141,top+48,127,34);
    rd_place(owner,BOARD_BACK,w-150,top+48,136,34);
    for(int id=BOARD_LEFT;id<=BOARD_RIGHT;id++) {
        HWND list=GetDlgItem(owner,id);
        int width=half-27;
        rd_place(owner,id,(id==BOARD_LEFT?0:half)+14,top+125,width,max(30,h-top-169));
        ListView_SetBkColor(list,PAPER);ListView_SetTextBkColor(list,PAPER);ListView_SetTextColor(list,INK);
        ListView_SetColumnWidth(list,0,rd_px(owner,width-224));
        ListView_SetColumnWidth(list,1,rd_px(owner,82));ListView_SetColumnWidth(list,2,rd_px(owner,119));
    }
    pending(owner);
}
void rd_board_paint(rd_paint *p,const wchar_t *peer) {
    int half=p->w/2,top=RD_VIEW_TOP;
    rd_box(p,0,top,p->w,92,0,SIDE,SIDE);
    rd_box(p,half,top,1,p->h-top-32,0,LINE,LINE);
    rd_glyph(p,19,top+15,20,0xe770,BRAND);
    rd_label(p,53,top+4,half-222,39,L"Этот компьютер",17,600,INK,0);
    rd_glyph(p,half+19,top+15,20,0xe7f4,BRAND);
    rd_label(p,half+53,top+4,half-65,39,peer,17,600,INK,0);
    rd_label(p,16,top+89,half-26,33,*board.folder?board.folder:L"Перетащите сюда файл или папку для отправки.",14,400,MUTED,0);
    rd_label(p,half+16,top+89,half-26,33,L"Файлы, предложенные владельцем в этом сеансе",14,400,MUTED,0);
}
void rd_board_reset(HWND owner) {
    ListView_DeleteAllItems(GetDlgItem(owner,BOARD_LEFT));
    ListView_DeleteAllItems(GetDlgItem(owner,BOARD_RIGHT));
    SecureZeroMemory(&board,sizeof(board));
}
static void folder(HWND owner,int choose) {
    if(choose){
        HRESULT hr=OleInitialize(NULL);
        BROWSEINFOW bi={.hwndOwner=owner,.lpszTitle=L"Локальная папка для отправки файлов",
            .ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE};
        PIDLIST_ABSOLUTE pid=SHBrowseForFolderW(&bi);
        wchar_t picked[MAX_PATH];
        int ok=pid&&SHGetPathFromIDListW(pid,picked);
        if(pid)CoTaskMemFree(pid);
        if(SUCCEEDED(hr))OleUninitialize();
        if(!ok)return;
        wcscpy(board.folder,picked);
    }
    if(!*board.folder)return;
    HWND list=GetDlgItem(owner,BOARD_LEFT);
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    ListView_DeleteAllItems(list);
    WIN32_FIND_DATAW info;
    wchar_t spec[MAX_PATH+4];
    swprintf(spec,ARRAYSIZE(spec),L"%ls\\*",board.folder);
    HANDLE it=FindFirstFileW(spec,&info);
    if(it!=INVALID_HANDLE_VALUE){
        do {
            if(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM))continue;
            FILETIME local;SYSTEMTIME date;
            wchar_t stamp[20]=L"";
            if(FileTimeToLocalFileTime(&info.ftLastWriteTime,&local)&&FileTimeToSystemTime(&local,&date))
                swprintf(stamp,20,L"%02d.%02d.%04d",date.wDay,date.wMonth,date.wYear);
            if(add_file(list,info.cFileName,((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow,stamp)>=4095)break;
        }while(FindNextFileW(it,&info));
        FindClose(it);
    }
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(list,NULL,TRUE);InvalidateRect(owner,NULL,FALSE);
}
static void row_state(HWND owner,const wchar_t *s) {
    HWND list=GetDlgItem(owner,BOARD_RIGHT);
    if(board.history)ListView_SetItemText(list,board.history-1,2,(LPWSTR)s);
}
int rd_board_message(rd_transfer *t,HWND owner,rd_connection *peer,rd_message_type type,const void *data,uint32_t n,rd_report report) {
    if(board.bytes&&(type==RD_MSG_FILE_TRANSFER||type==RD_MSG_PRINT_JOB))
        return rd_connection_send(peer,RD_MSG_FILE_STATE,(const uint8_t[]){0},1);
    if(type==RD_MSG_FILE_TRANSFER&&board.shown&&!t->file&&!t->folder){
        wchar_t name[MAX_PATH];
        uint64_t size;
        if(rd_file_metadata(data,n,name,&size))goto decline;
        HWND list=GetDlgItem(owner,BOARD_RIGHT);
        if(ListView_GetItemCount(list)>=256)ListView_DeleteItem(list,0);
        board.history=1+add_file(list,name,size,L"Предложен");
        if(!board.history)goto decline;
        ListView_EnsureVisible(list,board.history-1,FALSE);
        memcpy(board.offer,data,n);board.bytes=n;
        pending(owner);report(L"Новый файл. Нажмите «Скачать» и выберите место сохранения.");
        return 0;
decline:
        return rd_connection_send(peer,RD_MSG_FILE_STATE,(const uint8_t[]){0},1);
    }
    if(board.bytes&&type==RD_MSG_FILE_STATE&&n==1&&(*(const uint8_t*)data==3||!*(const uint8_t*)data)){
        SecureZeroMemory(board.offer,sizeof(board.offer));board.bytes=0;
        row_state(owner,L"Отменено");board.history=0;pending(owner);
    }
    int receiving=t->receiving&&board.history;
    int rc=rd_file_message(t,owner,peer,type,data,n,report);
    if(receiving&&!t->file){
        row_state(owner,!rc&&(type==RD_MSG_FILE_DATA||(type==RD_MSG_FILE_STATE&&n==33&&*(const uint8_t*)data==6))?L"Завершено":L"Остановлено");
        board.history=0;pending(owner);
    }
    return rc;
}
void rd_board_action(int id,rd_transfer *t,HWND owner,rd_connection *peer,rd_report report) {
    if(id==BOARD_FOLDER||id==BOARD_REFRESH){folder(owner,id==BOARD_FOLDER);return;}
    if(id==BOARD_ACCEPT||id==BOARD_DECLINE){
        if(!board.bytes)return;
        unsigned n=board.bytes;board.bytes=0;
        if(id==BOARD_DECLINE){
            rd_connection_send(peer,RD_MSG_FILE_STATE,(const uint8_t[]){0},1);
            row_state(owner,L"Отклонён");board.history=0;
        }else{
            rd_file_message(t,owner,peer,RD_MSG_FILE_TRANSFER,board.offer,n,report);
            row_state(owner,t->receiving?L"Загрузка":L"Закрыто");
            if(!t->receiving)board.history=0;
        }
        SecureZeroMemory(board.offer,sizeof(board.offer));pending(owner);return;
    }
    if(board.bytes){report(L"Сначала примите или отклоните предложенный файл.");return;}
    if(id==BOARD_SEND_FOLDER){rd_folder_offer(t,owner,report,NULL);return;}
    HWND list=GetDlgItem(owner,BOARD_LEFT);
    int index=board.shown?ListView_GetNextItem(list,-1,LVNI_SELECTED):-1;
    if(index<0){rd_file_offer(t,owner,peer,report);return;}
    wchar_t leaf[MAX_PATH]={0},path[MAX_PATH];
    ListView_GetItemText(list,index,0,leaf,MAX_PATH);
    if(!*leaf||wcspbrk(leaf,L"/\\:")||wcslen(board.folder)+wcslen(leaf)+2>MAX_PATH){
        report(L"Выберите файл с более коротким путём.");return;
    }
    swprintf(path,MAX_PATH,L"%ls\\%ls",board.folder,leaf);
    if(GetFileAttributesW(path)&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)){
        report(L"Выберите обычный файл в указанной папке.");return;
    }
    rd_file_offer_selected(t,owner,peer,report,path);
}
