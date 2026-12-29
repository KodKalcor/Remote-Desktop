#ifndef UNICODE
#define UNICODE
#endif
#include "rd_window.h"
#include "rd_board.h"
#include "rd_agent.h"
#include "rd_record.h"
#include <shlobj.h>
#include "rd_background.h"
#include "rd_updates.h"
#include "rd_book.h"
#include "rd_devices.h"
#include "rd_audit.h"
#include "rd_local.h"
#include "rd_direct.h"
#include <shellapi.h>
#include <commdlg.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <wchar.h>
#include <windowsx.h>

static const wchar_t *UI_CLASS_NAME=L"RemoteDesktopUI";
static const wchar_t *VIDEO_CLASS_NAME=L"RemoteDesktopVideo";
static LRESULT CALLBACK ui_wnd_proc(HWND,UINT,WPARAM,LPARAM);
static LRESULT CALLBACK video_wnd_proc(HWND,UINT,WPARAM,LPARAM);
static INT_PTR CALLBACK settings_dialog_proc(HWND,UINT,WPARAM,LPARAM);
static void ui_layout(rd_ui *ui);
static void ui_paint_video(HWND hwnd, rd_ui *ui);
static void ui_convert_frame(rd_ui *ui);
static int ui_load_connections(rd_ui *ui);
static int ui_connections_path(wchar_t *path,size_t cap);
static void fullscreen(rd_ui *ui);

static int idle(rd_ui *u) {
    return u->state==RD_UI_STATE_DISCONNECTED||u->state==RD_UI_STATE_ERROR;
}
static void prefs(rd_ui *u,int save) {
    wchar_t file[MAX_PATH],value[32];
    if(ui_connections_path(file,MAX_PATH)) return;
    wcscpy(wcsrchr(file,L'\\')+1,L"settings.ini");
    rd_ui_config *c=&u->config;
    struct {const wchar_t *name; int *field,low,high;} entries[]={
        {L"quality",&c->quality,20,95},{L"fps",&c->fps_limit,1,60},
        {L"history",&c->show_connection_bar,0,1},{L"stats",&c->show_statusbar,0,1},
        {L"audio",&c->enable_audio,0,1},{L"dark",&c->dark,0,1},
        {L"compact",&c->compact_book,0,1},{L"recordIn",&c->automatic_in,0,1},
        {L"recordOut",&c->automatic_out,0,1},{L"showCursor",&c->show_cursor,0,1},
        {L"perDevice",&c->per_device,0,1}
    };
    for(size_t i=0;i<ARRAYSIZE(entries);i++){
        if(save) {
            swprintf(value,32,L"%d",*entries[i].field);
            WritePrivateProfileStringW(L"desktop",entries[i].name,value,file);
        } else {
            int v=GetPrivateProfileIntW(L"desktop",entries[i].name,*entries[i].field,file);
            if(v>=entries[i].low&&v<=entries[i].high)*entries[i].field=v;
        }
    }
}
void rd_ui_config_default(rd_ui_config *c) {
    if(!c) return;
    *c=(rd_ui_config){.width=1070,.height=750,.show_toolbar=1,.show_statusbar=0,.show_cursor=1,
        .show_connection_bar=1,.quality=80,.fps_limit=30,.enable_audio=1,.enable_clipboard=1,.enable_file_transfer=1,.dpi_aware=1};
    strcpy(c->theme,"light");
}

typedef struct {int id,width;const wchar_t *label;wchar_t icon;} action_button;
static const action_button actions[]={
    {RD_UI_BTN_SHARE,33,L"Разрешения сеанса",0xe72e},
    {RD_UI_BTN_FILE_XFER,33,L"Передача файлов",0xe8a5},
    {RD_UI_BTN_DISPLAY,51,L"Выбрать монитор",0xe7f4},
    {RD_UI_BTN_ZOOM,33,L"Масштаб 100 % или по размеру окна",0xe8a3},
    {RD_UI_BTN_FULLSCREEN,33,L"Во весь экран · F11",0xe740},
    {RD_UI_BTN_CHAT,33,L"Чат",0xe8bd},
    {RD_UI_BTN_CLIPBOARD,33,L"Отправить текст из буфера обмена",0xe77f},
    {RD_UI_BTN_KEYBOARD,33,L"Сочетания клавиш",0xe765},
    {RD_UI_BTN_AI,33,L"ИИ-агенты",0xe943},
    {RD_UI_BTN_SNAPSHOT,33,L"Сохранить снимок",0xe722},
    {RD_UI_BTN_RECORD,33,L"Начать или завершить запись",0xe7c8},
    {RD_UI_BTN_MORE,33,L"Другие действия",0xe712},
    {RD_UI_BTN_DISCONNECT,34,L"Отключиться",0xe8bb}
};
static void ui_layout(rd_ui *u) {
    if(!u||!u->hwnd_video) return;
    HWND w=u->hwnd;
    RECT rc;
    GetClientRect(w,&rc);
    if(!rc.right || !rc.bottom)return;
    int width=rd_units(w,rc.right),h=rd_units(w,rc.bottom);
    int home=idle(u),on=u->state==RD_UI_STATE_CONNECTED;
    int files=on&&(u->files_only||u->board);
    rd_home_layout(u,width,h);
    int x=width-10;
    for(size_t i=ARRAYSIZE(actions);i-->0;) {
        const action_button *a=&actions[i];
        HWND b=GetDlgItem(w,a->id);
        int quit=a->id==RD_UI_BTN_DISCONNECT;
        int show=!home&&(quit||(on&&(!files||a->id==RD_UI_BTN_CHAT||a->id==RD_UI_BTN_SHARE||a->id==RD_UI_BTN_FILE_XFER)));
        ShowWindow(b,show?SW_SHOWNA:SW_HIDE);
        if(!show) continue;
        x-=a->width;
        rd_place(w,a->id,x,41,a->width,32);
        x-=2;
        if(a->id==RD_UI_BTN_KEYBOARD)EnableWindow(b,!!(u->access&RD_ACCESS_CONTROL));
        if(a->id==RD_UI_BTN_DISPLAY||a->id==RD_UI_BTN_FILE_XFER)
            rd_style(b,(a->id==RD_UI_BTN_DISPLAY||files)?RD_SELECTED:RD_PLAIN,a->icon,PAPER);
        if(a->id==RD_UI_BTN_AI)EnableWindow(b,!!(u->access&RD_ACCESS_AI));
        if(a->id==RD_UI_BTN_FILE_XFER||a->id==RD_UI_BTN_CLIPBOARD)
            EnableWindow(b,!!(u->access&RD_ACCESS_EXCHANGE));
    }
    HWND settings=GetDlgItem(w,RD_UI_BTN_SETTINGS);
    SetWindowTextW(settings,home?L"Настройки":L"");
    rd_style(settings,RD_PLAIN,home?0xe713:0xe700,SIDE);
    if(!home)rd_place(w,RD_UI_BTN_SETTINGS,width-44,3,34,31);
    int waiting=u->state==RD_UI_STATE_AUTHENTICATING&&GetPropW(w,L"RD.OfferPassword");
    ShowWindow(GetDlgItem(w,RD_UI_BTN_LOGIN),waiting?SW_SHOWNA:SW_HIDE);
    if(waiting)rd_place(w,RD_UI_BTN_LOGIN,(width-226)/2,h/2+57,226,43);
    rd_board_layout(w,files,u->files_only,width,h);
    int bottom=u->config.show_statusbar?32:0;
    ShowWindow(u->hwnd_video,on&&!files?SW_SHOWNA:SW_HIDE);
    if(on&&!files)rd_place(w,1090,0,76,width,h-76-bottom);
    InvalidateRect(w,NULL,FALSE);
}
static void paint_window(rd_ui *u) {
    rd_paint p;
    rd_begin(&p,u->hwnd);
    int home=idle(u),on=u->state==RD_UI_STATE_CONNECTED;
    if(home) rd_home_paint(u,&p);
    else {
        rd_box(&p,0,0,p.w+2,p.h+2,0,PAPER,PAPER);
        rd_box(&p,0,0,p.w,38,0,SIDE,SIDE);
        rd_logo(&p,10,6);
        rd_label(&p,50,0,140,37,L"Remote Desktop",15,600,INK,0);
        rd_tabs_paint(u,&p,0);
        rd_box(&p,12,48,18,18,9,on?GREEN:MUTED,on?GREEN:MUTED);
        rd_glyph(&p,15,51,12,0xe73e,RGB(255,255,255));
        rd_glyph(&p,42,49,16,0xe72e,on?GREEN:MUTED);
        rd_box(&p,66,48,1,18,0,LINE,LINE);
        rd_label(&p,77,38,148,37,u->target,15,600,INK,0);
        const wchar_t *mode=!on?L"Подключение…":(u->files_only||u->board)?L"Передача файлов":
            (u->access&RD_ACCESS_CONTROL)?L"Управление":L"Просмотр";
        int span=p.w-724;
        if(on&&!u->files_only&&!u->board&&!u->config.show_statusbar){
            wchar_t stat[60];
            swprintf(stat,ARRAYSIZE(stat),L"%d мс",u->current_latency);
            if(u->current_latency>0&&span>228) {
                rd_label(&p,226+span-68,38,64,37,stat,13,400,MUTED,DT_RIGHT);
                span-=78;
            }
            if(*u->notice)mode=u->notice;
        }
        rd_label(&p,226,38,span,37,mode,14,400,MUTED,0);
        rd_box(&p,0,75,p.w,1,0,LINE,LINE);
        if(on&&(u->files_only||u->board))rd_board_paint(&p,u->target);
        else if(!on) {
            int y=p.h/2;
            rd_box(&p,p.w/2-36,y-105,72,72,32,SOFT,SOFT);
            rd_glyph(&p,p.w/2-17,y-86,34,0xe7f4,BRAND);
            rd_label(&p,15,y-21,p.w-30,34,u->notice,23,600,INK,DT_CENTER);
            rd_label(&p,15,y+16,p.w-30,28,u->target,17,400,MUTED,DT_CENTER);
        }
    }
    if(home || !on || u->config.show_statusbar || u->files_only || u->board) {
        rd_box(&p,0,p.h-32,p.w+1,33,0,SIDE,SIDE);
        rd_box(&p,0,p.h-32,p.w,1,0,LINE,LINE);
        COLORREF dot=home||on?GREEN:RGB(246,152,42);
        rd_box(&p,18,p.h-20,8,8,4,dot,dot);
        rd_label(&p,36,p.h-32,p.w-(on?475:190),32,u->notice,13,400,INK,0);
        wchar_t stats[128];
        if(on && !u->files_only) {
            unsigned codec=(unsigned)(UINT_PTR)GetPropW(u->hwnd,L"RD.Format");
            swprintf(stats,128,L"%d × %d    %.0f FPS    %d мс    %.1f Мбит/с    %ls    %ls",
                     u->frame_width,u->frame_height,u->current_fps,u->current_latency,u->current_bitrate,
                     codec==RD_FRAME_FLAG_HEVC?L"H.265":codec==RD_FRAME_FLAG_AVC?L"H.264":L"JPEG",
                     GetPropW(u->hwnd,L"RD.Direct")?L"P2P":L"TLS");
            rd_label(&p,p.w-443,p.h-32,423,32,stats,13,400,MUTED,DT_RIGHT);
        } else {
            rd_glyph(&p,p.w-141,p.h-23,14,0xe72e,MUTED);
            rd_label(&p,p.w-120,p.h-32,117,32,L"Шифрование TLS",13,400,MUTED,0);
        }
    }
    rd_end(&p);
}

rd_ui *rd_ui_create(const rd_ui_config *config,const rd_ui_callbacks *callbacks) {
    rd_ui *ui=calloc(1,sizeof(*ui));
    if(!ui) return NULL;
    if(config)ui->config=*config;
    else rd_ui_config_default(&ui->config);
    if(callbacks)ui->callbacks=*callbacks;
    ui->hinstance=GetModuleHandleW(NULL);
    InitializeCriticalSection(&ui->frame_lock);
    INITCOMMONCONTROLSEX icc={sizeof(icc),ICC_BAR_CLASSES|ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSEXW wc={.cbSize=sizeof(wc),.style=CS_HREDRAW|CS_VREDRAW|CS_DBLCLKS,.lpfnWndProc=ui_wnd_proc,
        .hIcon=LoadIconW(ui->hinstance,MAKEINTRESOURCEW(101)),.hInstance=ui->hinstance,.hCursor=LoadCursorW(NULL,IDC_ARROW),.lpszClassName=UI_CLASS_NAME};
    RegisterClassExW(&wc);
    wc.lpfnWndProc=video_wnd_proc;wc.lpszClassName=VIDEO_CLASS_NAME;
    RegisterClassExW(&wc);
    prefs(ui,0);
    rd_share_preferences(ui->config.automatic_in,ui->config.show_cursor);
    rd_dark=ui->config.dark;
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int width=min(work.right-work.left,MulDiv(ui->config.width,GetDpiForSystem(),96));
    int height=min(work.bottom-work.top,MulDiv(ui->config.height,GetDpiForSystem(),96));
    HWND parent=rd_tabs_parent();
    HWND w=CreateWindowExW((parent?0:WS_EX_APPWINDOW)|WS_EX_CONTROLPARENT,UI_CLASS_NAME,L"Remote Desktop",
        (parent?WS_CHILD|WS_CLIPSIBLINGS:WS_OVERLAPPEDWINDOW)|WS_CLIPCHILDREN,
        parent?0:(work.left+work.right-width)/2,parent?0:(work.top+work.bottom-height)/2,
        width,height,parent,NULL,ui->hinstance,ui);
    if(!w) {rd_ui_destroy(ui);return NULL;}
    rd_brand_window(w);
    DragAcceptFiles(w,TRUE);
    ui_load_connections(ui);
    rd_home_init(ui);
    if(!ui->share){rd_ui_destroy(ui);return NULL;}
    HWND tips=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,NULL,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,w,NULL,ui->hinstance,NULL);
    for(size_t i=0;i<ARRAYSIZE(actions);i++){
        const action_button *a=&actions[i];
        HWND child=rd_button(w,a->id,L"",a->id==RD_UI_BTN_DISCONNECT?RD_DANGER:RD_PLAIN,a->icon);
        TOOLINFOW t={.cbSize=sizeof(t),.uFlags=TTF_IDISHWND|TTF_SUBCLASS,
            .hwnd=w,.uId=(UINT_PTR)child,.lpszText=(LPWSTR)a->label};
        SendMessageW(tips,TTM_ADDTOOLW,0,(LPARAM)&t);
    }
    rd_button(w,RD_UI_BTN_LOGIN,L"Войти по паролю",RD_SECONDARY,0xe72e);
    rd_button(w,RD_UI_BTN_OFFER,L"Отправить файл",RD_PRIMARY,0xe8a5);
    rd_board_create(w);
    ui->hwnd_video=CreateWindowExW(0,VIDEO_CLASS_NAME,NULL,WS_CHILD|WS_CLIPSIBLINGS,
        0,0,0,0,w,(HMENU)1090,ui->hinstance,NULL);
    ui_layout(ui);
    rd_update_palette(w);
    rd_ui_status(ui,L"Готов к подключению");
    if (ui->callbacks.on_settings_changed)ui->callbacks.on_settings_changed(&ui->config,ui->callbacks.user_data);
    return ui;
}
/* Destroy UI */
void rd_ui_destroy(rd_ui *ui) {
    if (!ui) return;
    DeleteCriticalSection(&ui->frame_lock);
    free(ui->frame_buffer);
    if (ui->frame_bitmap) DeleteObject(ui->frame_bitmap);
    free(ui->connections);
    if (IsWindow(ui->hwnd)) DestroyWindow(ui->hwnd);
    UnregisterClassW(UI_CLASS_NAME, ui->hinstance);
    UnregisterClassW(VIDEO_CLASS_NAME, ui->hinstance);
    free(ui);
}

/* Run UI message loop */
int rd_ui_run(rd_ui *ui) {
    if (!ui) return -1;
    ui->running = 1;

    rd_tabs_init(ui);
    if(!rd_tabs_parent()&&!GetPropW(ui->hwnd,L"RD.TrayStart"))ShowWindow(ui->hwnd, SW_SHOW);
    UpdateWindow(ui->hwnd);
    SetFocus(GetDlgItem(ui->hwnd,H_ADDRESS));
    SetTimer(ui->hwnd, 1, 20, NULL);

    MSG msg;
    while (ui->running && GetMessage(&msg, NULL, 0, 0)>0) {
        if(rd_chat_route(&msg))continue;
        if (idle(ui)) {
            int id=GetDlgCtrlID(msg.hwnd);
            if(msg.message==WM_KEYDOWN && msg.wParam==VK_RETURN && id==H_ADDRESS) {
                rd_home_command(ui,RD_UI_BTN_CONNECT,0);
                continue;
            }
            if (IsDialogMessageW(ui->hwnd,&msg)) continue;
        }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    KillTimer(ui->hwnd, 1);
    return 0;
}

/* Stop UI */
void rd_ui_stop(rd_ui *ui) {
    if (ui) {
        ui->running = 0;
        PostMessage(ui->hwnd, WM_CLOSE, 0, 0);
    }
}

/* Get window handle */
HWND rd_ui_get_window(rd_ui *ui) {
    return ui ? ui->hwnd : NULL;
}


static void invalidate_footer(rd_ui *u) {
    if(u->state==RD_UI_STATE_CONNECTED&&!u->config.show_statusbar&&!u->board&&!u->files_only){
        RECT header={rd_px(u->hwnd,220),rd_px(u->hwnd,38),rd_px(u->hwnd,980),rd_px(u->hwnd,75)};
        InvalidateRect(u->hwnd,&header,FALSE);
        return;
    }
    RECT rc;
    GetClientRect(u->hwnd,&rc);
    rc.top=max(0,rc.bottom-rd_px(u->hwnd,33));
    InvalidateRect(u->hwnd,&rc,FALSE);
}
void rd_ui_status(rd_ui *u,const wchar_t *message) {
    if(!u) return;
    if(message!=u->notice)swprintf(u->notice,ARRAYSIZE(u->notice),L"%ls",message?message:L"");
    invalidate_footer(u);
}
void rd_ui_video_bytes(rd_ui *u,uint32_t bytes){u->media_bytes+=bytes;}
void rd_ui_ping(rd_ui *u,unsigned latency) {
    u->current_latency=(int)latency;
    if(GetTickCount64()-u->fps_last_time>1500&&!u->fps_counter){
        u->current_fps=0;u->current_bitrate=0;u->fps_last_time=GetTickCount64();
    }
    invalidate_footer(u);
}
void rd_ui_recording(rd_ui *u,int active) {
    u->recording=active;
    HWND b=GetDlgItem(u->hwnd,RD_UI_BTN_RECORD);
    rd_style(b,active?RD_DANGER:RD_PLAIN,active?0xe71a:0xe7c8,PAPER);
}
void rd_ui_set_access(rd_ui *u,unsigned mode) {
    u->access=mode;
    if(!(mode&RD_ACCESS_EXCHANGE)){u->board=0;rd_board_reset(u->hwnd);}
    ui_layout(u);
    rd_ui_status(u,u->files_only?L"Подключено для передачи файлов":
        mode&RD_ACCESS_CONTROL?L"Управление включено":L"Только просмотр");
}
void rd_ui_set_state(rd_ui *u,rd_ui_state state,const char *message) {
    if(!u)return;
    if(state!=RD_UI_STATE_AUTHENTICATING)rd_ui_close_password(u,state==RD_UI_STATE_CONNECTED);
    u->state=state;
    rd_tabs_changed(u);
    rd_share_suspend(!idle(u));
    if(state!=RD_UI_STATE_CONNECTED) {
        if(u->config.fullscreen)fullscreen(u);
        u->access=0;u->has_new_frame=0;
        u->board=0;rd_board_reset(u->hwnd);
        if(u->frame_bitmap)DeleteObject(u->frame_bitmap);
        u->frame_bitmap=NULL;
        u->frame_width=u->frame_height=u->fps_counter=u->current_latency=0;
        u->current_fps=u->current_bitrate=0;u->media_bytes=0;u->fps_last_time=GetTickCount64();
        u->mode=0;
        rd_style(GetDlgItem(u->hwnd,RD_UI_BTN_ZOOM),RD_PLAIN,0xe8a3,PAPER);
        InvalidateRect(u->hwnd_video,NULL,FALSE);
    }
    wchar_t text[256]={0};
    if(message)MultiByteToWideChar(CP_UTF8,0,message,-1,text,256);
    rd_ui_status(u,text);
    ui_layout(u);
    if(idle(u)) SetFocus(GetDlgItem(u->hwnd,H_ADDRESS));
    else if(state==RD_UI_STATE_CONNECTED&&!u->files_only) SetFocus(u->hwnd_video);
    if(u->callbacks.on_status_change)u->callbacks.on_status_change(state,message,u->callbacks.user_data);
}
void rd_ui_connect_prompt(rd_ui *u,const char *host,uint16_t port) {
    rd_home_prefill(u,host,port);
}
static void fullscreen(rd_ui *u) {
    HWND w=u->hwnd;
    if(rd_tabs_parent()){PostMessageW(rd_tabs_parent(),RD_TAB_FULLSCREEN,(WPARAM)w,0);return;}
    u->config.fullscreen=!u->config.fullscreen;
    if (u->config.fullscreen) {
        u->saved_window.length=sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(w,&u->saved_window);
        MONITORINFO m={.cbSize=sizeof(m)};
        GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&m);
        RECT r=m.rcMonitor;
        SetWindowLongPtrW(w,GWL_STYLE,WS_POPUP|WS_VISIBLE|WS_CLIPCHILDREN);
        SetWindowPos(w,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(w,GWL_STYLE,WS_OVERLAPPEDWINDOW|WS_VISIBLE|WS_CLIPCHILDREN);
        SetWindowPlacement(w,&u->saved_window);
        SetWindowPos(w,NULL,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER);
    }
    ui_layout(u);
}
static RECT view_area(rd_ui *u,RECT rc) {
    if(!u->mode)return rd_fit(rc.right,rc.bottom,u->frame_width,u->frame_height);
    int w=u->frame_width,h=u->frame_height;
    int x=w<rc.right?(rc.right-w)/2:-GetScrollPos(u->hwnd_video,SB_HORZ);
    int y=h<rc.bottom?(rc.bottom-h)/2:-GetScrollPos(u->hwnd_video,SB_VERT);
    return (RECT){x,y,x+w,y+h};
}
static void scrollbars(rd_ui *u) {
    HWND v=u->hwnd_video;
    RECT rc;
    GetClientRect(v,&rc);
    for(int dir=0;dir<=1;dir++) {
        SCROLLINFO info={.cbSize=sizeof(info),.fMask=SIF_PAGE|SIF_RANGE,.nMin=0,
            .nMax=u->mode?max(0,(dir?u->frame_height:u->frame_width)-1):0,
            .nPage=(UINT)max(1,dir?rc.bottom:rc.right)};
        SetScrollInfo(v,dir,&info,TRUE);
    }
}
static void card_preview(rd_ui *u){
    UINT_PTR peer=(UINT_PTR)GetPropW(u->hwnd,L"RD.TabPeer");
    if(!peer||u->state!=RD_UI_STATE_CONNECTED||!u->frame_bitmap)return;
    char id[16];
    snprintf(id,sizeof(id),"%09u",(unsigned)peer-1);
    for(int i=0;i<u->connection_count;i++)if(!strcmp(u->connections[i].id,id)){
        int ok=rd_preview_save(id,u->frame_bitmap);
        rd_ui_status(u,ok?L"Миниатюра сохранена на этом компьютере":L"Не удалось сохранить миниатюру");
        if(ok)rd_tabs_reload(u->hwnd);
        return;
    }
    rd_ui_status(u,L"Сначала добавьте этот ID в адресную книгу.");
}
static void snapshot(rd_ui *u) {
    if(!u->frame_bitmap)return;
    wchar_t path[MAX_PATH]=L"Remote Desktop.bmp";
    OPENFILENAMEW dialog={.lStructSize=sizeof(dialog),.hwndOwner=u->hwnd,.lpstrTitle=L"Сохранить снимок экрана",
        .lpstrFile=path,.nMaxFile=MAX_PATH,.lpstrDefExt=L"bmp",.lpstrFilter=L"Изображение BMP\0*.bmp\0",
        .Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT};
    if(!GetSaveFileNameW(&dialog))return;
    BITMAP bm;
    if(!GetObjectW(u->frame_bitmap,sizeof(bm),&bm))return;
    DWORD size=(DWORD)bm.bmWidthBytes*bm.bmHeight;
    BITMAPINFOHEADER header={.biSize=sizeof(header),.biWidth=bm.bmWidth,.biHeight=-bm.bmHeight,.biPlanes=1,
        .biBitCount=32,.biCompression=BI_RGB,.biSizeImage=size};
    BITMAPFILEHEADER file={.bfType=0x4d42,.bfOffBits=sizeof(file)+sizeof(header),.bfSize=sizeof(file)+sizeof(header)+size};
    FILE *f=_wfopen(path,L"wb");
    int ok=f&&fwrite(&file,sizeof(file),1,f)&&fwrite(&header,sizeof(header),1,f)&&fwrite(bm.bmBits,size,1,f);
    if(f&&fclose(f))ok=0;
    rd_ui_status(u,ok?L"Снимок сохранён":L"Не удалось сохранить снимок");
}
/* Update frame from decoder thread */
void rd_ui_update_frame(rd_ui *ui, const rd_frame_info *info, const void *data) {
    if (!ui || !info || !data) return;

    EnterCriticalSection(&ui->frame_lock);

    /* Resize buffer if needed */
    size_t required = (size_t)info->width * info->height * 4;
    if (!required || info->data_size!=required || info->stride!=info->width*4) {
        LeaveCriticalSection(&ui->frame_lock);
        return;
    }
    if (ui->frame_buffer_size < required) {
        void *larger=realloc(ui->frame_buffer,required);
        if (!larger) { LeaveCriticalSection(&ui->frame_lock); return; }
        ui->frame_buffer=larger;
        ui->frame_buffer_size = required;
    }

    if (ui->frame_buffer) {
        memcpy(ui->frame_buffer, data, required);
        ui->frame_info = *info;
        ui->has_new_frame = 1;

        /* Trigger repaint */
        InvalidateRect(ui->hwnd_video,NULL,FALSE);
    }

    LeaveCriticalSection(&ui->frame_lock);

    /* Update FPS counter */
    uint64_t now=GetTickCount64();
    ui->fps_counter++;
    if (now - ui->fps_last_time >= 1000) {
        ui->current_fps = ui->fps_counter * 1000.0 / (now - ui->fps_last_time);
        ui->current_bitrate=ui->media_bytes*0.008/(now-ui->fps_last_time);
        ui->media_bytes=0;
        ui->fps_counter = 0;
        ui->fps_last_time = now;

        invalidate_footer(ui);
    }
}

/* Show settings dialog */
int rd_ui_show_settings_dialog(rd_ui *ui, rd_ui_config *config) {
    if (!ui || !config) return -1;
    return DialogBoxParamW(ui->hinstance, MAKEINTRESOURCEW(102), ui->hwnd,
                           settings_dialog_proc, (LPARAM)config);
}

/* Add connection to list */
int rd_ui_add_connection(rd_ui *ui, const rd_connection_info *info) {
    return rd_contact_change(ui,info,RD_CONTACT_ADD);
}
int rd_ui_remove_connection(rd_ui *ui,const char *id){
    if(!id||strlen(id)>=64)return -1;
    rd_connection_info entry={0};
    strcpy(entry.id,id);
    return rd_contact_change(ui,&entry,RD_CONTACT_REMOVE);
}

/* Get connection list */
int rd_ui_get_connections(rd_ui *ui, rd_connection_info *connections, int max_count) {
    if (!ui || !connections) return -1;
    int count = ui->connection_count < max_count ? ui->connection_count : max_count;
    if (count>0) memcpy(connections, ui->connections, count * sizeof(rd_connection_info));
    return count;
}

/* Save/load settings: simple key=value text file */
int rd_ui_save_settings(rd_ui *ui, const char *path) {
    if (!ui || !path) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    const rd_ui_config *c = &ui->config;
    fprintf(f,
            "width=%d\nheight=%d\nfullscreen=%d\n"
            "show_toolbar=%d\nshow_statusbar=%d\nshow_connection_bar=%d\n"
            "quality=%d\nfps_limit=%d\n"
            "enable_audio=%d\nenable_clipboard=%d\nenable_file_transfer=%d\n"
            "theme=%s\ndpi_aware=%d\nremember_window_pos=%d\n",
            c->width, c->height, c->fullscreen ? 1 : 0,
            c->show_toolbar ? 1 : 0, c->show_statusbar ? 1 : 0,
            c->show_connection_bar ? 1 : 0,
            c->quality, c->fps_limit,
            c->enable_audio ? 1 : 0, c->enable_clipboard ? 1 : 0,
            c->enable_file_transfer ? 1 : 0,
            c->theme, c->dpi_aware ? 1 : 0, c->remember_window_pos ? 1 : 0);

    int failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    return failed ? -1 : 0;
}

int rd_ui_load_settings(rd_ui *ui, const char *path) {
    if (!ui || !path) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;

    rd_ui_config *c = &ui->config;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *key = line;
        const char *val = eq + 1;

        if (strcmp(key, "width") == 0) c->width = atoi(val);
        else if (strcmp(key, "height") == 0) c->height = atoi(val);
        else if (strcmp(key, "fullscreen") == 0) c->fullscreen = atoi(val) ? 1 : 0;
        else if (strcmp(key, "show_toolbar") == 0) c->show_toolbar = atoi(val) ? 1 : 0;
        else if (strcmp(key, "show_statusbar") == 0) c->show_statusbar = atoi(val) ? 1 : 0;
        else if (strcmp(key, "show_connection_bar") == 0) c->show_connection_bar = atoi(val) ? 1 : 0;
        else if (strcmp(key, "quality") == 0) c->quality = atoi(val);
        else if (strcmp(key, "fps_limit") == 0) c->fps_limit = atoi(val);
        else if (strcmp(key, "enable_audio") == 0) c->enable_audio = atoi(val) ? 1 : 0;
        else if (strcmp(key, "enable_clipboard") == 0) c->enable_clipboard = atoi(val) ? 1 : 0;
        else if (strcmp(key, "enable_file_transfer") == 0) c->enable_file_transfer = atoi(val) ? 1 : 0;
        else if (strcmp(key, "theme") == 0) {
            strncpy(c->theme, val, sizeof(c->theme) - 1);
            c->theme[sizeof(c->theme) - 1] = '\0';
        } else if (strcmp(key, "dpi_aware") == 0) c->dpi_aware = atoi(val) ? 1 : 0;
        else if (strcmp(key, "remember_window_pos") == 0) c->remember_window_pos = atoi(val) ? 1 : 0;
    }
    fclose(f);

    if (c->width < 320) c->width = 320;
    if (c->height < 240) c->height = 240;
    if (c->quality < 0) c->quality = 0;
    if (c->quality > 100) c->quality = 100;
    if (c->fps_limit < 1) c->fps_limit = 1;
    if (c->fps_limit > 60) c->fps_limit = 60;

    if (ui->hwnd) {
        ui_layout(ui);
    }
    if (ui->callbacks.on_settings_changed) {
        ui->callbacks.on_settings_changed(&ui->config, ui->callbacks.user_data);
    }
    return 0;
}


static LRESULT CALLBACK ui_wnd_proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    rd_ui *u=(rd_ui*)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(m==WM_CREATE) {
        u=((CREATESTRUCTW *)b)->lpCreateParams;
        u->hwnd=w;
        SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)u);
        return 0;
    }
    if (m==WM_GETMINMAXINFO) {
        ((MINMAXINFO*)b)->ptMinTrackSize=(POINT){rd_px(w,915),rd_px(w,665)};
        return 0;
    }
    if(!u) return DefWindowProcW(w,m,a,b);
    if(m==WM_CLOSE&&rd_tabs_close_current(w))return 0;
    if(rd_background_events(w,m,a,b,u->sharing,idle(u)))return 0;
    switch(m) {
    case WM_LBUTTONDOWN:{
        RECT area;GetClientRect(w,&area);
        if(!u->busy&&rd_tabs_click(u,rd_units(w,GET_X_LPARAM(b)),rd_units(w,GET_Y_LPARAM(b)),rd_units(w,area.right),idle(u)))return 0;
        break;
    }
    case RD_TAB_ATTACH:rd_tabs_attach(w,(HWND)a);return 0;
    case RD_TAB_DETACH:rd_tabs_detach(w,(HWND)a);return 0;
    case RD_TAB_SWITCH:rd_tabs_activate(w,(HWND)a);return 0;
    case RD_TAB_REFRESH:ui_layout(u);return 0;
    case RD_TAB_FOCUS:
        SetFocus(idle(u)?GetDlgItem(w,H_ADDRESS):u->hwnd_video);
        return 0;
    case RD_TAB_FULLSCREEN:
        if(!rd_tabs_parent()&&GetParent((HWND)a)==w&&GetPropW((HWND)a,L"RD.TabRank"))fullscreen(u);
        return 0;
    case RD_TAB_BOOK:
        if(u->busy){SetTimer(w,211,400,NULL);return 0;}
        ui_load_connections(u);if(idle(u))rd_home_refresh(u);return 0;
    case WM_DROPFILES: {
        HDROP drop=(HDROP)a;
        wchar_t path[MAX_PATH]={0};
        unsigned n=DragQueryFileW(drop,0xffffffff,NULL,0);
        if(n==1&&DragQueryFileW(drop,0,NULL,0)<MAX_PATH)DragQueryFileW(drop,0,path,MAX_PATH);
        DragFinish(drop);
        if(u->busy)return 0;
        if(!*path){rd_ui_status(u,L"Перетащите один файл или одну папку с коротким путём.");return 0;}
        u->busy=1;
        if(u->sharing)rd_share_drop(path);
        else if(u->state==RD_UI_STATE_CONNECTED&&(u->access&RD_ACCESS_EXCHANGE)&&u->callbacks.on_drop)
            u->callbacks.on_drop(path,u->callbacks.user_data);
        else rd_ui_status(u,L"Для отправки нужен сеанс с разрешением «Файлы и текст».");
        u->busy=0;
        return 0;
    }
    case WM_CLOSE:
        if(rd_share_stop())return 0;
        break;
    case WM_DESTROY:
        rd_tabs_destroy(w);KillTimer(w,1);u->running=0;PostQuitMessage(0);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paint_window(u);return 0;
    case RD_UI_LATENCY:return u->current_latency;
    case RD_UI_FRAME_WIDTH:return u->frame_bitmap?u->frame_width:0;
    case RD_SOCKET_EVENT:
    case WM_TIMER:
        if(m==WM_TIMER&&a==211){KillTimer(w,211);PostMessageW(w,RD_TAB_BOOK,0,0);return 0;}
        if(m==WM_TIMER&&a==RD_UPDATE_TIMER&&!u->busy&&!rd_tabs_busy(w)){
            u->busy=1;
            int available=idle(u)&&!u->sharing&&!rd_share_has_peer();
            int syncing=rd_account_tick(u,available);
            rd_updates_tick(w,available&&!syncing);
            u->busy=0;
            return 0;
        }
        if((m==RD_SOCKET_EVENT||a==1) && !u->busy && u->callbacks.on_tick) {
            u->busy=1;u->callbacks.on_tick(u->callbacks.user_data);u->busy=0;
        }
        return 0;
    case RD_SHARING:
        if(u->sharing!=(int)a) {
            u->sharing=(int)a;
            rd_tabs_changed(u);
            ui_layout(u);
            rd_ui_status(u,a?L"Входящее подключение · для исходящего откройте новую вкладку":L"Готов к подключению");
        }
        return 0;
    case RD_UI_FRAME_READY:return u->state==RD_UI_STATE_CONNECTED&&u->frame_bitmap!=NULL;
    case WM_SIZE:if(a!=SIZE_MINIMIZED){ui_layout(u);rd_tabs_resize(w);}return 0;
    case WM_DPICHANGED: {
        RECT *r=(RECT*)b;
        SetWindowPos(w,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        ui_layout(u);
        return 0;
    }
    case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:
        return rd_colors(m,a,b,PAPER);
    case WM_COMMAND: {
        int id=LOWORD(a);
        if(id>=RD_UI_DISPLAY_BASE&&id<RD_UI_DISPLAY_BASE+RD_DISPLAY_LIMIT) {
            if(!u->busy && u->state==RD_UI_STATE_CONNECTED && !u->files_only && u->callbacks.on_action) {
                u->busy=1;
                u->callbacks.on_action(id,u->callbacks.user_data);
                u->busy=0;
            }
            return 0;
        }
        if(rd_home_command(u,id,HIWORD(a))) return 0;
        switch(id) {
        case RD_UI_BTN_LOGIN:
            if(!u->busy&&u->state==RD_UI_STATE_AUTHENTICATING&&u->callbacks.on_action)
                u->callbacks.on_action(id,u->callbacks.user_data);
            return 0;
        case RD_UI_BTN_DISCONNECT:
            if(!idle(u)&&!u->busy&&u->callbacks.on_disconnect)u->callbacks.on_disconnect(u->callbacks.user_data);
            return 0;
        case RD_UI_BTN_FULLSCREEN:if(u->state==RD_UI_STATE_CONNECTED&&!u->files_only)fullscreen(u);break;
        case RD_UI_BTN_ZOOM:
            u->mode=!u->mode;
            rd_style(GetDlgItem(w,id),u->mode?RD_TINT:RD_PLAIN,0xe8a3,PAPER);
            scrollbars(u);InvalidateRect(u->hwnd_video,NULL,FALSE);break;
        case RD_UI_BTN_SETTINGS:
            u->busy=1;
            if(rd_ui_show_settings_dialog(u,&u->config)==IDOK) {
                prefs(u,1);
                rd_share_preferences(u->config.automatic_in,u->config.show_cursor);
                rd_dark=u->config.dark;
                rd_update_palette(w);
                ui_layout(u);
                if(u->callbacks.on_settings_changed)u->callbacks.on_settings_changed(&u->config,u->callbacks.user_data);
            }
            u->busy=0;break;
        case RD_UI_BTN_FILE_XFER:case BOARD_BACK:
            if(!u->busy && u->state==RD_UI_STATE_CONNECTED && !u->files_only && (u->access&RD_ACCESS_EXCHANGE)){
                if(u->callbacks.on_action)u->callbacks.on_action(RD_UI_RELEASE,u->callbacks.user_data);
                u->board=id==RD_UI_BTN_FILE_XFER&&!u->board;
                ui_layout(u);
                SetFocus(u->board?GetDlgItem(w,BOARD_LEFT):u->hwnd_video);
            }
            return 0;
        case RD_UI_BTN_SHARE:{
            if(u->state!=RD_UI_STATE_CONNECTED)break;
            wchar_t info[300];
            swprintf(info,ARRAYSIZE(info),L"Экран    %ls\nМышь и клавиатура    %ls\nФайлы и буфер обмена    %ls\nЗвук    %ls\nИИ-агенты    %ls\n\nПрава меняет владелец устройства.",
              u->access&RD_ACCESS_VIEW?L"Да":L"Нет",u->access&RD_ACCESS_CONTROL?L"Да":L"Нет",
              u->access&RD_ACCESS_EXCHANGE?L"Да":L"Нет",u->access&RD_ACCESS_SOUND?L"Да":L"Нет",
              u->access&RD_ACCESS_AI?L"По запросу":L"Нет");
            MessageBoxW(w,info,L"Разрешения сеанса",MB_OK|MB_ICONINFORMATION);
            break;
        }
        case RD_UI_BTN_KEYBOARD:{
            if(u->state!=RD_UI_STATE_CONNECTED||u->board||!u->callbacks.on_input||!(u->access&RD_ACCESS_CONTROL))break;
            static const struct {const wchar_t *title;int modifier,key;} keys[]={
                {L"Esc",0,VK_ESCAPE},{L"Tab",0,VK_TAB},{L"Alt + Tab",VK_MENU,VK_TAB},
                {L"Ctrl + A",VK_CONTROL,'A'},{L"Ctrl + C",VK_CONTROL,'C'},
                {L"Ctrl + V",VK_CONTROL,'V'},{L"Ctrl + Z",VK_CONTROL,'Z'},
                {L"F11",0,VK_F11}
            };
            HMENU menu=CreatePopupMenu();
            if(!menu)break;
            for(unsigned k=0;k<ARRAYSIZE(keys);k++)AppendMenuW(menu,MF_STRING,k+1,keys[k].title);
            RECT r;GetWindowRect(GetDlgItem(w,id),&r);
            unsigned k=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,r.right,r.bottom,0,w,NULL);
            DestroyMenu(menu);
            if(!k||k>ARRAYSIZE(keys)||!(u->access&RD_ACCESS_CONTROL))break;
            k--;
            int sequence[]={keys[k].modifier,keys[k].key,keys[k].key,keys[k].modifier};
            for(int j=0;j<4;j++)if(sequence[j]){
                rd_input_event event={.type=j<2?RD_INPUT_KEY_DOWN:RD_INPUT_KEY_UP};
                event.data.key.key=(rd_key_code)sequence[j];
                u->callbacks.on_input(&event,u->callbacks.user_data);
            }
            break;
        }
        case RD_UI_BTN_MORE: {
            if(u->state!=RD_UI_STATE_CONNECTED || u->files_only)break;
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,RD_UI_BTN_SNAPSHOT,L"Сохранить снимок экрана…");
            AppendMenuW(menu,MF_STRING,RD_UI_PREVIEW,L"Сохранить миниатюру для карточки");
            AppendMenuW(menu,MF_STRING,RD_UI_BTN_RECORD,u->recording?L"Завершить запись":L"Записать видео…");
            AppendMenuW(menu,MF_STRING,RD_UI_BTN_DISPLAY,L"Выбрать монитор…");
            if(GetPropW(w,L"RD.VideoChoice")){
                static const wchar_t *names[]={L"Автоматически",L"H.264",L"H.265",L"JPEG · чёткий текст"};
                HMENU codecs=CreatePopupMenu();
                unsigned choice=(unsigned)(UINT_PTR)GetPropW(w,L"RD.VideoChoice")-1;
                for(unsigned i=0;i<ARRAYSIZE(names);i++)AppendMenuW(codecs,MF_STRING|(i==choice?MF_CHECKED:0),RD_UI_CODEC_BASE+i,names[i]);
                AppendMenuW(menu,MF_POPUP,(UINT_PTR)codecs,L"Формат видео");
            }
            RECT r;
            GetWindowRect(GetDlgItem(w,id),&r);
            int command=TrackPopupMenu(menu,TPM_RETURNCMD,r.left,r.bottom,0,w,NULL);
            DestroyMenu(menu);
            if(command) PostMessageW(w,WM_COMMAND,command,0);
            break;
        }
        case RD_UI_PREVIEW:card_preview(u);break;
        case RD_UI_BTN_SNAPSHOT:u->busy=1;snapshot(u);u->busy=0;break;
        case RD_UI_CODEC_BASE:case RD_UI_CODEC_BASE+1:case RD_UI_CODEC_BASE+2:case RD_UI_CODEC_BASE+3:
        case RD_UI_BTN_RECORD:case RD_UI_BTN_DISPLAY:
        case RD_UI_BTN_OFFER:case RD_UI_BTN_CLIPBOARD:
        case BOARD_FOLDER:case BOARD_ACCEPT:case BOARD_DECLINE:case BOARD_REFRESH:case BOARD_SEND_FOLDER:
        case RD_UI_BTN_CHAT:case RD_UI_BTN_AI:
            if(!u->busy&&u->callbacks.on_action){
                u->busy=1;
                u->callbacks.on_action(id,u->callbacks.user_data);
                u->busy=0;
            }
            break;
        }
        if(u->state==RD_UI_STATE_CONNECTED && !u->files_only && !u->board && GetForegroundWindow()==w)
            SetFocus(u->hwnd_video);
        return 0;
    }
    }
    return DefWindowProcW(w,m,a,b);
}
/* Video window procedure */
static LRESULT CALLBACK video_wnd_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    rd_ui *ui=(rd_ui*)GetWindowLongPtrW(GetParent(hwnd),GWLP_USERDATA);
    if (!ui) return DefWindowProcW(hwnd,msg,w,l);
    if(msg==WM_SIZE) { scrollbars(ui);return 0; }
    if(msg==WM_HSCROLL || msg==WM_VSCROLL) {
        int dir=msg==WM_HSCROLL?SB_HORZ:SB_VERT;
        SCROLLINFO si={.cbSize=sizeof(si),.fMask=SIF_ALL};
        GetScrollInfo(hwnd,dir,&si);
        int n=si.nPos;
        switch(LOWORD(w)) {
        case SB_LINELEFT:n-=32;break;
        case SB_LINERIGHT:n+=32;break;
        case SB_PAGELEFT:n-=(int)si.nPage;break;
        case SB_PAGERIGHT:n+=(int)si.nPage;break;
        case SB_THUMBTRACK:case SB_THUMBPOSITION:n=si.nTrackPos;break;
        }
        SetScrollPos(hwnd,dir,n,TRUE);
        InvalidateRect(hwnd,NULL,FALSE);
        return 0;
    }
    if (msg==WM_PAINT) { ui_paint_video(hwnd,ui); return 0; }
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_LBUTTONDOWN && ui->state!=RD_UI_STATE_CONNECTED) {
        if (ui->state==RD_UI_STATE_DISCONNECTED || ui->state==RD_UI_STATE_ERROR)
            rd_ui_connect_prompt(ui,NULL,0);
        return 0;
    }
    if (msg==WM_KILLFOCUS || (msg==WM_CAPTURECHANGED && ui->mouse_buttons)) {
        ui->mouse_buttons=0;
        if (ui->callbacks.on_action && ui->state==RD_UI_STATE_CONNECTED)
            ui->callbacks.on_action(RD_UI_RELEASE,ui->callbacks.user_data);
    }
    if (msg==WM_KEYDOWN && w==VK_F11) {
        SendMessageW(ui->hwnd,WM_COMMAND,RD_UI_BTN_FULLSCREEN,0);
        return 0;
    }
    if (msg==WM_SYSKEYDOWN && w==VK_F4) return DefWindowProcW(hwnd,msg,w,l);
    if (ui->board || ui->files_only || !ui->callbacks.on_input || !(ui->access & RD_ACCESS_CONTROL) ||
        ui->state!=RD_UI_STATE_CONNECTED || !ui->frame_bitmap)
        return DefWindowProcW(hwnd,msg,w,l);
    rd_input_event event={0};
    if (msg>=WM_MOUSEMOVE && msg<=WM_MOUSEWHEEL) {
        RECT rc;
        GetClientRect(hwnd,&rc);
        RECT view=view_area(ui,rc);
        POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if (msg==WM_MOUSEWHEEL) ScreenToClient(hwnd,&pt);
        if (rd_map_pointer(view,pt,&event.data.mouse.x,&event.data.mouse.y,
                           ui->mouse_buttons!=0)) return 0;
        if (msg==WM_MOUSEMOVE) event.type=RD_INPUT_MOUSE_MOVE;
        else if (msg==WM_MOUSEWHEEL) {
            event.type=RD_INPUT_MOUSE_WHEEL;
            event.data.mouse.wheel_delta=GET_WHEEL_DELTA_WPARAM(w);
        } else {
            int btn=(msg-WM_LBUTTONDOWN)/3;
            int up=(msg-WM_LBUTTONDOWN)%3==1;
            event.type=up?RD_INPUT_MOUSE_UP:RD_INPUT_MOUSE_DOWN;
            event.data.mouse.button=(rd_mouse_button)btn;
            if (up) {
                ui->mouse_buttons &= ~(1<<btn);
                if (!ui->mouse_buttons && GetCapture()==hwnd) ReleaseCapture();
            } else {
                ui->mouse_buttons |= 1<<btn;
                SetFocus(hwnd);
                SetCapture(hwnd);
            }
        }
    } else if (msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN || msg==WM_KEYUP || msg==WM_SYSKEYUP) {
        if (w==VK_F11 || !rd_key_to_vk((rd_key_code)w)) return 0;
        event.type=(msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN)?RD_INPUT_KEY_DOWN:RD_INPUT_KEY_UP;
        event.data.key.key=(rd_key_code)w;
        event.data.key.is_extended=!!(l & (1<<24));
    } else return DefWindowProcW(hwnd,msg,w,l);
    ui->callbacks.on_input(&event,ui->callbacks.user_data);
    return 0;
}

static LRESULT CALLBACK slider_skin(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR context) {
    (void)context;
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(w,slider_skin,id);
    if(msg==WM_PAINT){
        RECT thumb={0},track={0};
        SendMessageW(w,TBM_GETTHUMBRECT,0,(LPARAM)&thumb);
        SendMessageW(w,TBM_GETCHANNELRECT,0,(LPARAM)&track);
        rd_paint p;
        rd_begin(&p,w);
        int x=rd_units(w,(thumb.left+thumb.right)/2),y=p.h/2;
        int left=rd_units(w,track.left),right=rd_units(w,track.right);
        rd_box(&p,0,0,p.w+2,p.h+2,0,PAPER,PAPER);
        rd_box(&p,left,y-2,right-left,4,2,LINE,LINE);
        rd_box(&p,left,y-2,x-left,4,2,BRAND,BRAND);
        rd_box(&p,x-8,y-8,16,16,8,BRAND,BRAND);
        if(GetFocus()==w)rd_box(&p,x-4,y-4,8,8,4,PAPER,PAPER);
        rd_end(&p);
        return 0;
    }
    return DefSubclassProc(w,msg,a,b);
}

static void update_help(HWND hwnd) {
    const wchar_t *help=IsDlgButtonChecked(hwnd,2072)?
        L"Фоновые проверки отключены. Нажмите «Проверить сейчас», чтобы узнать о новой версии и решить, устанавливать ли её.":
        IsDlgButtonChecked(hwnd,2071)?
        L"Проверяем GitHub при запуске и каждые 6 часов. После завершения сеанса установим обновление, перезапустим программу и сообщим номер версии.":
        L"Проверяем GitHub при запуске и каждые 6 часов. Перед загрузкой покажем номер версии и размер пакета. Для установки нужно ваше согласие.";
    SetDlgItemTextW(hwnd,1502,help);
}
static void settings_page(HWND hwnd,unsigned page) {
    static const struct {wchar_t icon;const wchar_t *help;int controls[12];} sections[]={
        {0xe771,L"Выберите вид главного окна и панели сеанса.",{1003,2036,1002,1005,2039,2090}},
        {0xe72e,L"Настройте входящие подключения в главном окне, когда сеанс завершён. Пароль и служба сохраняются отдельно.",{2025,2060,2026,2091,2092}},
        {0xe7f4,L"Вы задаёте верхний предел. При задержках программа временно снижает качество и частоту кадров.",{2021,2022,2023,1503,1504,2011,2012,2001,2002,2037,2038}},
        {0xe767,L"Звук передаётся, если владелец второго компьютера разрешил его в сеансе.",{1004}},
        {0xe8b7,L"Откройте файлы на панели сеанса. Получатель выбирает место сохранения каждого файла.",{2034}},
        {0xe7c8,L"Автоматические записи сохраняются без звука в папке «Видео» текущего пользователя.",{2031,2032,2033}},
        {0xe943,L"Выберите, какие действия сможет запрашивать ИИ-агент. Доступ включается отдельно для каждого сеанса.",{2024}},
        {0xe774,L"По умолчанию соединение идёт через сервер. Настройки прямой передачи и повторного запроса действуют со следующего сеанса.",{2061,2080,2081,2082,2083}},
        {0xe895,NULL,{2070,2071,2072,2073,2074}}
    };
    if(page>=ARRAYSIZE(sections))return;
    wchar_t heading[64];
    GetDlgItemTextW(hwnd,2050+page,heading,ARRAYSIZE(heading));
    SetDlgItemTextW(hwnd,1500,heading);
    if(page==8)update_help(hwnd);
    else SetDlgItemTextW(hwnd,1502,sections[page].help);
    for(unsigned i=0;i<ARRAYSIZE(sections);i++){
        rd_style(GetDlgItem(hwnd,2050+i),i==page?RD_TINT:RD_QUIET,sections[i].icon,PAPER);
        for(unsigned j=0;j<ARRAYSIZE(sections[i].controls)&&sections[i].controls[j];j++)
            ShowWindow(GetDlgItem(hwnd,sections[i].controls[j]),i==page?SW_SHOWNA:SW_HIDE);
    }
    RedrawWindow(hwnd,NULL,NULL,RDW_ERASE|RDW_INVALIDATE|RDW_ALLCHILDREN);
}

static INT_PTR CALLBACK settings_dialog_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    INT_PTR color=rd_colors(msg,w,l,PAPER);
    if(color)return color;
    if (msg==WM_INITDIALOG) {
        rd_brand_window(hwnd);
        for(int i=1500;i<=1501;i++)rd_textfont(GetDlgItem(hwnd,i),19,600);
        rd_style(GetDlgItem(hwnd,2092),RD_SECONDARY,0xe9d9,PAPER);
        rd_style(GetDlgItem(hwnd,2091),RD_SECONDARY,0xe72e,PAPER);
        EnableWindow(GetDlgItem(hwnd,2091),!rd_tabs_parent()&&!rd_share_has_peer());
        rd_style(GetDlgItem(hwnd,2090),RD_SECONDARY,0xe77b,PAPER);
        EnableWindow(GetDlgItem(hwnd,2090),!rd_tabs_parent());
        rd_style(GetDlgItem(hwnd,2060),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(hwnd,2061),RD_SECONDARY,0,PAPER);
        HWND host=GetDlgItem(GetParent(hwnd),H_HOST);
        EnableWindow(GetDlgItem(hwnd,2060),IsWindowEnabled(GetDlgItem(host,1121)));
        EnableWindow(GetDlgItem(hwnd,2061),IsWindowEnabled(GetDlgItem(host,1116)));
        for(int i=2031;i<=2039;i++)if(i!=2035)
            rd_style(GetDlgItem(hwnd,i),i==2033||i==2034||i==2039?RD_SECONDARY:RD_PLAIN,0,PAPER);
        for(int i=2024;i<=2026;i++)rd_style(GetDlgItem(hwnd,i),RD_SECONDARY,0,PAPER);
        for(int i=1002;i<=1005;i++)rd_style(GetDlgItem(hwnd,i),RD_PLAIN,0,PAPER);
        rd_style(GetDlgItem(hwnd,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(hwnd,IDCANCEL),RD_SECONDARY,0,PAPER);
        rd_ui_config *c=(rd_ui_config *)l;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,l);
        CheckDlgButton(hwnd,1002,c->show_statusbar);
        CheckDlgButton(hwnd,1003,c->show_connection_bar);
        CheckDlgButton(hwnd,1004,c->enable_audio);
        CheckDlgButton(hwnd,1005,c->dark);
        CheckDlgButton(hwnd,2031,c->automatic_in);
        CheckDlgButton(hwnd,2032,c->automatic_out);
        CheckDlgButton(hwnd,2036,c->compact_book);
        CheckDlgButton(hwnd,2037,c->per_device);
        CheckDlgButton(hwnd,2038,c->show_cursor);
        rd_network_options(hwnd,0);
        SendDlgItemMessageW(hwnd,2001,TBM_SETRANGE,TRUE,MAKELONG(20,95));
        SendDlgItemMessageW(hwnd,2001,TBM_SETPOS,TRUE,c->quality);
        SendDlgItemMessageW(hwnd,2002,TBM_SETRANGE,TRUE,MAKELONG(1,60));
        SendDlgItemMessageW(hwnd,2002,TBM_SETPOS,TRUE,c->fps_limit);
        for(int i=2001;i<=2002;i++)SetWindowSubclass(GetDlgItem(hwnd,i),slider_skin,1,0);
        for(int i=2070;i<=2072;i++)rd_style(GetDlgItem(hwnd,i),RD_PLAIN,0,PAPER);
        rd_textfont(GetDlgItem(hwnd,2073),14,500);
        rd_style(GetDlgItem(hwnd,2074),RD_SECONDARY,0xe72c,PAPER);
        rd_updates_controls(hwnd);
        settings_page(hwnd,0);
    }
    if(msg==WM_COMMAND&&LOWORD(w)>=2050&&LOWORD(w)<=2058){
        settings_page(hwnd,LOWORD(w)-2050);return TRUE;
    }
    if(msg==WM_COMMAND&&(LOWORD(w)==2060||LOWORD(w)==2061)){
        SendMessageW(GetDlgItem(GetParent(hwnd),H_HOST),WM_COMMAND,LOWORD(w)==2060?1131:1132,(LPARAM)hwnd);
        return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(w)>=2070&&LOWORD(w)<=2072&&HIWORD(w)==BN_CLICKED){
        update_help(hwnd);return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(w)==2074){
        if(rd_updates_save(hwnd,1))EndDialog(hwnd,IDCANCEL);
        return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(w)==2092){
        rd_audit_dialog(hwnd);return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(w)==2091){
        if(!rd_tabs_parent()&&!rd_share_has_peer())rd_devices_dialog(hwnd,NULL);
        return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(w)==2090){
        rd_account_show(hwnd,(rd_ui *)GetWindowLongPtrW(GetParent(hwnd),GWLP_USERDATA));
        return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(w)==2039) {
        MessageBoxW(hwnd,L"1. Введите ID и нажмите «Подключиться». Сверьте код с владельцем, прежде чем он нажмёт «Разрешить».\n\n2. Пока ждёте ответа, нажмите «Войти по паролю». Подойдёт одноразовый или постоянный пароль. По умолчанию дополнительное разрешение не требуется. Права можно изменить в разделе «Пароль и доступ».\n\n3. На Android откройте «Принять сеанс», разрешите касания и выберите приложения. Управляйте левой кнопкой, перетаскиванием и колёсиком. Правая кнопка возвращает назад.",
            L"Remote Desktop · Как подключиться",MB_OK|MB_ICONINFORMATION);return TRUE;
    }
    if(msg==WM_COMMAND&&(LOWORD(w)==2033||LOWORD(w)==2034)) {
        wchar_t path[MAX_PATH]={0};
        if(LOWORD(w)==2033) {
            if(rd_record_folder(path))path[0]=0;
        }else {
            PWSTR dir=NULL;
            if(SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads,0,NULL,&dir))){
                if(wcslen(dir)<MAX_PATH)wcscpy(path,dir);
                CoTaskMemFree(dir);
            }
        }
        if(!path[0]||(INT_PTR)ShellExecuteW(hwnd,L"open",path,NULL,NULL,SW_SHOWNORMAL)<=32)
            MessageBoxW(hwnd,L"Не удалось открыть папку.",L"Remote Desktop",MB_ICONWARNING);
        return TRUE;
    }
    if(msg==WM_COMMAND && LOWORD(w)==2026) {
        rd_background_settings(hwnd);return TRUE;
    }
    if(msg==WM_COMMAND && LOWORD(w)==2025) {
        SendMessageW(GetDlgItem(GetParent(hwnd),H_HOST),WM_COMMAND,1130,(LPARAM)hwnd);
        return TRUE;
    }
    if(msg==WM_COMMAND && LOWORD(w)==2024) {
        rd_agent_settings(hwnd);
        return TRUE;
    }
    const int presets[][2]={{52,60},{80,30},{95,30}};
    if(msg==WM_COMMAND && LOWORD(w)>=2021 && LOWORD(w)<=2023) {
        for(int j=0;j<2;j++)SendDlgItemMessageW(hwnd,2001+j,TBM_SETPOS,TRUE,presets[LOWORD(w)-2021][j]);
        msg=WM_HSCROLL;
    }
    if (msg==WM_INITDIALOG || msg==WM_HSCROLL) {
        int values[2];
        for (int i=0;i<2;++i) {
            values[i]=(int)SendDlgItemMessageW(hwnd,2001+i,TBM_GETPOS,0,0);
            wchar_t s[24];
            swprintf(s,24,i?L"%d кадр/с":L"%d %%",values[i]);
            SetDlgItemTextW(hwnd,2011+i,s);
        }
        for(int i=0;i<3;i++)rd_style(GetDlgItem(hwnd,2021+i),
           presets[i][0]==values[0]&&presets[i][1]==values[1]?RD_TINT:RD_SECONDARY,0,PAPER);
        return TRUE;
    }
    if (msg==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL)) {
        rd_ui_config *c=(rd_ui_config *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
        if (LOWORD(w)==IDOK) {
            if(!rd_updates_save(hwnd,0))return TRUE;
            rd_network_options(hwnd,1);
            c->show_statusbar=IsDlgButtonChecked(hwnd,1002);
            c->show_connection_bar=IsDlgButtonChecked(hwnd,1003);
            c->enable_audio=IsDlgButtonChecked(hwnd,1004);
            c->dark=IsDlgButtonChecked(hwnd,1005);
            c->automatic_in=IsDlgButtonChecked(hwnd,2031);
            c->automatic_out=IsDlgButtonChecked(hwnd,2032);
            c->compact_book=IsDlgButtonChecked(hwnd,2036);
            c->per_device=IsDlgButtonChecked(hwnd,2037);
            c->show_cursor=IsDlgButtonChecked(hwnd,2038);
            c->quality=(int)SendDlgItemMessageW(hwnd,2001,TBM_GETPOS,0,0);
            c->fps_limit=(int)SendDlgItemMessageW(hwnd,2002,TBM_GETPOS,0,0);
        }
        EndDialog(hwnd,LOWORD(w));
        return TRUE;
    }
    return FALSE;
}

/* Paint video frame */
static void ui_paint_video(HWND hwnd, rd_ui *ui) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT rc;
    GetClientRect(hwnd, &rc);

    EnterCriticalSection(&ui->frame_lock);

    if (ui->has_new_frame && ui->frame_buffer) {
        int resized=ui->frame_width!=(int)ui->frame_info.width || ui->frame_height!=(int)ui->frame_info.height;
        ui_convert_frame(ui);
        if(resized){scrollbars(ui);invalidate_footer(ui);}
        ui->has_new_frame = 0;
    }

    if (ui->frame_bitmap) {
        HDC memdc = CreateCompatibleDC(hdc);
        HBITMAP old = SelectObject(memdc, ui->frame_bitmap);

        RECT view=view_area(ui,rc);
        int saved=SaveDC(hdc);
        ExcludeClipRect(hdc,view.left,view.top,view.right,view.bottom);
        SetDCBrushColor(hdc,rd_dark?RGB(37,42,51):RGB(123,128,134));
        FillRect(hdc,&rc,(HBRUSH)GetStockObject(DC_BRUSH));
        RestoreDC(hdc,saved);
        int width=view.right-view.left,height=view.bottom-view.top;
        if(width==ui->frame_width&&height==ui->frame_height)
            BitBlt(hdc,view.left,view.top,width,height,memdc,0,0,SRCCOPY);
        else {
            SetStretchBltMode(hdc,HALFTONE);
            SetBrushOrgEx(hdc,0,0,NULL);
            StretchBlt(hdc,view.left,view.top,width,height,memdc,0,0,ui->frame_width,ui->frame_height,SRCCOPY);
        }

        SelectObject(memdc, old);
        DeleteDC(memdc);
    } else {
        FillRect(hdc,&rc,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(hdc,TRANSPARENT);
        SetTextColor(hdc,PAPER);
        DrawTextW(hdc,L"Получение изображения…",-1,&rc,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
    }

    LeaveCriticalSection(&ui->frame_lock);

    EndPaint(hwnd, &ps);
}

/* Convert frame to HBITMAP */
static void ui_convert_frame(rd_ui *ui) {
    if (!ui->frame_buffer) return;

    int w = ui->frame_info.width;
    int h = ui->frame_info.height;
    int stride = ui->frame_info.stride > 0 ? (int)ui->frame_info.stride : w * 4;

    if (ui->frame_bitmap) {
        if (ui->frame_width != w || ui->frame_height != h) {
            DeleteObject(ui->frame_bitmap);
            ui->frame_bitmap = NULL;
        }
    }

    if (!ui->frame_bitmap) {
        BITMAPINFO bmi = {0};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;  /* Top-down */
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void *bits;
        ui->frame_bitmap = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (ui->frame_bitmap) {
            ui->frame_width = w;
            ui->frame_height = h;
        }
    }

    if (ui->frame_bitmap) {
        BITMAP bm;
        GetObject(ui->frame_bitmap, sizeof(bm), &bm);
        uint8_t *dst = (uint8_t *)bm.bmBits;
        int dst_stride = bm.bmWidthBytes;

        for (int y = 0; y < h; y++) {
            memcpy(dst + y * dst_stride,
                   ui->frame_buffer + y * stride,
                   w * 4);
        }
    }
}

/* Load connections from storage */
/* Build path to the per-user connection store (%APPDATA%\RemoteDesktop\connections.dat).
 * Returns 0 on success, -1 if no writable location is available. */
static int ui_connections_path(wchar_t *path, size_t path_cch) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, (DWORD)(sizeof(appdata) / sizeof(appdata[0])));
    if (n == 0 || n >= sizeof(appdata) / sizeof(appdata[0])) return -1;

    if (_snwprintf(path, path_cch, L"%ls\\RemoteDesktop", appdata) < 0) return -1;
    path[path_cch - 1] = L'\0';
    if (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return -1;

    size_t len = wcslen(path);
    if (len + 16 >= path_cch) return -1;
    wcscat(path, L"\\connections.dat");
    return 0;
}

/* Load saved connections from storage */
static int ui_load_legacy(rd_ui *ui) {
    wchar_t path[MAX_PATH];
    if(!ui||ui_connections_path(path,MAX_PATH)!=0)return -1;
    FILE *f=_wfopen(path,L"rb");
    if(!f)return errno==ENOENT?0:-1;
    ui->connection_count=0;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len == 0 || line[0] == '#') continue;

        char *fields[9];
        int count = 0;
        char *p = line;
        while (count < 9) {
            fields[count++] = p;
            char *tab = strchr(p, '\t');
            if (!tab) break;
            *tab = '\0';
            p = tab + 1;
        }
        if (count < 8) continue;

        rd_connection_info info;
        memset(&info, 0, sizeof(info));
        if(strlen(fields[0])>=sizeof(info.id)||strlen(fields[1])>=sizeof(info.name)||
           strlen(fields[2])>=sizeof(info.host)) continue;
        strcpy(info.id,fields[0]);
        strcpy(info.name,fields[1]);
        strcpy(info.host,fields[2]);
        info.port = (uint16_t)strtoul(fields[3], NULL, 10);
        info.auth_method = (rd_auth_method)strtol(fields[4], NULL, 10);
        info.auto_connect = atoi(fields[5]);
        info.remember = atoi(fields[6]);
        info.last_connected = strtoull(fields[7], NULL, 10);

        info.favorite=count>=9 && atoi(fields[8]);
        if (info.id[0] == '\0' || info.host[0] == '\0') continue;

        if (ui->connection_count >= ui->connection_capacity) {
            int new_cap = ui->connection_capacity ? ui->connection_capacity * 2 : 16;
            rd_connection_info *new_list = realloc(ui->connections, new_cap * sizeof(rd_connection_info));
            if (!new_list){fclose(f);return -1;}
            ui->connections = new_list;
            ui->connection_capacity = new_cap;
        }
        ui->connections[ui->connection_count++] = info;
    }
    int ok=!ferror(f);
    fclose(f);
    return ok?0:-1;
}

/* Atomic files keep readers on the previous snapshot until commit. Every
 * writer re-reads the latest copy while holding the same per-session mutex. */
static int write_book(rd_ui *ui){
    wchar_t path[MAX_PATH],temp[MAX_PATH];
    if(ui_connections_path(path,MAX_PATH)||wcslen(path)>MAX_PATH-14)return -1;
    swprintf(temp,MAX_PATH,L"%ls.%08lx",path,GetCurrentProcessId());
    HANDLE h=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return -1;
    int ok=1;
    for(int i=0;i<ui->connection_count&&ok;i++){
        const rd_connection_info *c=ui->connections+i;
        char line[1024];DWORD written=0;
        int n=snprintf(line,sizeof(line),"%s\t%s\t%s\t%u\t%d\t%d\t%d\t%llu\t%d\n",
            c->id,c->name,c->host,(unsigned)c->port,(int)c->auth_method,!!c->auto_connect,
            !!c->remember,(unsigned long long)c->last_connected,!!c->favorite);
        ok=n>0&&n<(int)sizeof(line)&&WriteFile(h,line,n,&written,NULL)&&written==(DWORD)n;
    }
    ok=ok&&FlushFileBuffers(h);
    CloseHandle(h);
    if(ok){
        for(int i=0;i<5;i++){
            if(MoveFileExW(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return 0;
            if(GetLastError()!=ERROR_SHARING_VIOLATION)break;
            Sleep(15);
        }
    }
    DeleteFileW(temp);
    return -1;
}
/* catalog.json is authoritative. The old TSV file is kept as a projection for
 * older Windows clients. It has no WebDAV profile, group or session details. */
int rd_book_read(rd_catalog *data){
    if(!data)return -1;
    size_t n=0;
    char *bytes=malloc(RD_DAV_LIMIT);
    if(!bytes)return -1;
    int rc=rd_local_read(L"catalog.json",bytes,RD_DAV_LIMIT,&n);
    if(!rc)rc=rd_catalog_parse(data,bytes,n);
    free(bytes);
    if(rc!=1)return rc;
    memset(data,0,sizeof(*data));
    rd_ui old={0};
    rc=ui_load_legacy(&old);
    uint64_t now=rd_catalog_time();
    for(int i=old.connection_count-1;!rc&&i>=0;i--){
        rd_connection_info *c=old.connections+i;
        if(c->port||strlen(c->id)!=9||strspn(c->id,"0123456789")!=9)continue;
        if(rd_catalog_edit(data,c->id,!strcmp(c->name,c->id)?"":c->name,"",c->favorite,0)<0){rc=-1;break;}
        rd_person *p=rd_catalog_find(data,c->id);
        p->visit=c->last_connected<=now/1000?c->last_connected*1000:0;
        p->changed=p->visit?p->visit:1;
    }
    free(old.connections);
    return rc;
}
static int book_order(const void *pa,const void *pb){
    const rd_person *a=*(const rd_person *const *)pa,*b=*(const rd_person *const *)pb;
    if(a->visit!=b->visit)return a->visit>b->visit?-1:1;
    if(a->changed!=b->changed)return a->changed>b->changed?-1:1;
    return strcmp(a->id,b->id);
}
static int project_book(rd_ui *ui,const rd_catalog *book){
    const rd_person *order[RD_CONTACT_LIMIT];
    int count=0;
    for(unsigned i=0;i<book->count;i++)if(!book->contacts[i].deleted)order[count++]=book->contacts+i;
    qsort(order,count,sizeof(*order),book_order);
    rd_connection_info *v=count?calloc(count,sizeof(*v)):NULL;
    if(count&&!v)return -1;
    for(int i=0;i<count;i++){
        const rd_person *p=order[i];
        strcpy(v[i].id,p->id);strcpy(v[i].host,p->id);strcpy(v[i].name,*p->name?p->name:p->id);
        strcpy(v[i].group,p->group);
        v[i].last_connected=p->visit/1000;v[i].favorite=p->favorite;v[i].remember=1;
    }
    free(ui->connections);ui->connections=v;
    ui->connection_capacity=ui->connection_count=count;
    return 0;
}
static int ui_load_connections(rd_ui *ui){
    rd_catalog *snapshot=malloc(sizeof(*snapshot));
    if(!snapshot)return -1;
    int rc=rd_book_read(snapshot);
    if(!rc)rc=project_book(ui,snapshot);
    free(snapshot);return rc;
}
static int change_record(rd_catalog *book,const rd_connection_info *item,enum rd_edit_contact change){
    rd_person *old=rd_catalog_find(book,item->id);
    const char *name=strcmp(item->name,item->id)?item->name:"";
    if(change==RD_CONTACT_ADD){
        if(!old||old->deleted){
            if(rd_catalog_edit(book,item->id,name,item->group,item->favorite,0)<0)return -1;
            old=rd_catalog_find(book,item->id);
        }else if(!item->last_connected)return -1;
        if(item->last_connected&&item->last_connected<=rd_catalog_time()/1000){
            uint64_t last=item->last_connected*1000;
            if(old->visit<last)old->visit=last;
        }
        return 0;
    }
    if(!old||old->deleted)return -1;
    return rd_catalog_edit(book,item->id,change==RD_CONTACT_NAME?name:old->name,
        change==RD_CONTACT_GROUP?item->group:old->group,
        change==RD_CONTACT_FAVORITE?item->favorite:old->favorite,change==RD_CONTACT_REMOVE)<0?-1:0;
}
static int book_update(rd_ui *ui,const rd_connection_info *item,enum rd_edit_contact change,
                       const rd_catalog *merged,int clear,const rd_visit *visit){
    HANDLE mutex=CreateMutexW(NULL,FALSE,L"Local\\KodKalcor.RemoteDesktop.Book");
    if(!mutex)return -1;
    DWORD lock=WaitForSingleObject(mutex,2500);
    if(lock!=WAIT_OBJECT_0&&lock!=WAIT_ABANDONED){CloseHandle(mutex);return -1;}
    rd_catalog *book=malloc(sizeof(*book));
    char *json=NULL;
    rd_ui display={0};
    int ok=0;
    if(!book||rd_book_read(book))goto end;
    if(item&&change_record(book,item,change))goto end;
    if(merged&&rd_catalog_merge(book,merged))goto end;
    if(clear)rd_catalog_clear(book);
    if(visit&&rd_catalog_visit(book,visit)<0)goto end;
    size_t n=0;
    json=rd_catalog_write(book,&n);
    if(!json||project_book(&display,book)||rd_local_write(L"catalog.json",json,n))goto end;
    write_book(&display);
    if(ui){
        free(ui->connections);ui->connections=display.connections;display.connections=NULL;
        ui->connection_capacity=ui->connection_count=display.connection_count;
    }
    ok=1;
end:
    free(display.connections);free(json);free(book);
    ReleaseMutex(mutex);CloseHandle(mutex);
    if(ui&&IsWindow(ui->hwnd)){
        if(!ok)ui_load_connections(ui);
        if(idle(ui))rd_home_refresh(ui);
        if(ok)rd_tabs_reload(ui->hwnd);
    }
    return ok?0:-1;
}
int rd_contact_change(rd_ui *ui,const rd_connection_info *item,enum rd_edit_contact change){
    if(!ui||!item||!*item->id||strpbrk(item->id,"\r\n\t")||strpbrk(item->name,"\r\n\t")||
       strpbrk(item->group,"\r\n\t")||strpbrk(item->host,"\r\n\t"))return -1;
    return book_update(ui,item,change,NULL,0,NULL);
}
int rd_book_commit(rd_ui *ui,const rd_catalog *merged,int clear,const rd_visit *visit){
    return book_update(ui,NULL,RD_CONTACT_ADD,merged,clear,visit);
}
