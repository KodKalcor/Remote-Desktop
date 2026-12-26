#ifndef UNICODE
#define UNICODE
#endif
#include "rd_window.h"
#include "rd_identity.h"
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>
#include <time.h>

#define LEFT (RD_SHARE_WIDTH+34)
#define TOP 56
static HWND part(rd_ui *u,int id) { return GetDlgItem(u->hwnd,id); }
static void visible(rd_ui *u,int id,int yes) {
    ShowWindow(part(u,id),yes?SW_SHOWNA:SW_HIDE);
}
static LRESULT CALLBACK id_field(HWND h,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR data) {
    (void)data;
    if(m==WM_PASTE) {
        /* Never put the password portion of a full invitation in the ID field. */
        PostMessageW(GetParent(h),WM_COMMAND,H_PASTE,0);
        return 0;
    }
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,id_field,id);
    return DefSubclassProc(h,m,a,b);
}
static HWND input(rd_ui *u,int id,const wchar_t *hint,int limit,DWORD style) {
    HWND h=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL|style,
        0,0,1,1,u->hwnd,(HMENU)(INT_PTR)id,u->hinstance,NULL);
    rd_edit(h,hint,limit);
    if(id==H_ADDRESS)SetWindowSubclass(h,id_field,1,0);
    return h;
}
static void notify(rd_ui *u,const wchar_t *s) {
    rd_ui_status(u,s);
}
static void create_tabs(rd_ui *u) {
    const wchar_t *names[]={L"Недавние",L"Избранное",L"Адресная книга"};
    const wchar_t icons[]={0xe81c,0xe734,0xe8d4};
    for (int i=0;i<3;i++) rd_button(u->hwnd,H_RECENT+i,names[i],RD_TAB,icons[i]);
}
void rd_home_init(rd_ui *u) {
    HWND w=u->hwnd;
    u->share=rd_share_create(w);
    if(u->share) SetWindowLongPtrW(u->share,GWLP_ID,H_HOST);
    rd_button(w,H_NEW,L"Новое окно",RD_QUIET,0xe710);
    rd_button(w,RD_UI_BTN_SETTINGS,L"Настройки",RD_PLAIN,0xe713);
    input(u,H_ADDRESS,L"Введите ID",25,0);
    rd_textfont(part(u,H_ADDRESS),21,500);
    rd_button(w,H_PASTE,L"Вставить",RD_QUIET,0xe77f);
    HWND remember=CreateWindowExW(0,L"BUTTON",L"Запомнить ID",WS_CHILD|WS_TABSTOP|WS_VISIBLE|BS_AUTOCHECKBOX,
        0,0,0,0,w,(HMENU)H_REMEMBER,u->hinstance,NULL);
    rd_style(remember,RD_PLAIN,0,PAPER);
    rd_button(w,H_FILES,L"Передача файлов",RD_SECONDARY,0xe8b7);
    rd_button(w,RD_UI_BTN_CONNECT,L"Подключиться",RD_PRIMARY,0xe72a);
    create_tabs(u);
    input(u,H_FILTER,L"Поиск",80,0);
    rd_textfont(part(u,H_FILTER),14,400);
    rd_button(w,H_ADD,L"Добавить",RD_SECONDARY,0xe710);
    rd_button(w,H_BACK,L"",RD_QUIET,0xe76b);
    rd_button(w,H_NEXT,L"",RD_QUIET,0xe76c);
    for (int i=0;i<9;++i) {
        rd_button(w,H_ITEM+i,L"",RD_PLAIN,0xe7f4);
        rd_button(w,H_MORE+i,L"",RD_QUIET,0xe712);
    }
    rd_home_prefill(u,NULL,0);
}
void rd_home_prefill(rd_ui *u,const char *address,uint16_t unused) {
    (void)unused;
    char id[10];
    wchar_t label[16]=L"";
    if(address&&!rd_id_parse(address,id))rd_id_label(label,id);
    SetDlgItemTextW(u->hwnd,H_ADDRESS,label);
    SetFocus(part(u,H_ADDRESS));
}
static int read_address(rd_ui *u,rd_connection_info *out) {
    char value[64];
    GetDlgItemTextA(u->hwnd,H_ADDRESS,value,sizeof(value));
    if(rd_id_parse(value,out->id)) {
        notify(u,L"Введите девятизначный ID удалённого компьютера.");
        SetFocus(part(u,H_ADDRESS));return 0;
    }
    if(rd_share_is_self(out->id)) {
        notify(u,L"Это ваш ID. Введите ID другого компьютера.");
        return 0;
    }
    strcpy(out->host,out->id);
    strcpy(out->name,out->id);
    return 1;
}
static INT_PTR CALLBACK password_proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    INT_PTR color=rd_colors(m,a,b,PAPER);
    if(color)return color;
    if(m==WM_INITDIALOG) {
        rd_connection_info *c=(rd_connection_info*)b;
        SetWindowLongPtrW(w,GWLP_USERDATA,b);
        rd_brand_window(w);
        wchar_t label[16],title[50];
        rd_id_label(label,c->id);
        swprintf(title,50,L"ID   %ls",label);
        SetDlgItemTextW(w,1500,title);
        rd_textfont(GetDlgItem(w,1500),20,600);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(w,IDCANCEL),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(w,H_EYE),RD_PLAIN,0,PAPER);
        rd_textfont(GetDlgItem(w,H_CODE),17,500);
        SendDlgItemMessageW(w,H_CODE,EM_SETLIMITTEXT,63,0);
        SetDlgItemTextA(w,H_CODE,c->code);
        SetFocus(GetDlgItem(w,H_CODE));
        return FALSE;
    }
    if(m==WM_CLOSE || (m==WM_COMMAND && LOWORD(a)==IDCANCEL)) {
        EndDialog(w,IDCANCEL);return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==H_EYE) {
        SendDlgItemMessageW(w,H_CODE,EM_SETPASSWORDCHAR,IsDlgButtonChecked(w,H_EYE)?0:0x2022,0);
        InvalidateRect(GetDlgItem(w,H_CODE),NULL,TRUE);
        return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==IDOK) {
        rd_connection_info *c=(rd_connection_info*)GetWindowLongPtrW(w,GWLP_USERDATA);
        GetDlgItemTextA(w,H_CODE,c->code,sizeof(c->code));
        if(!rd_password_valid(c->code)) {
            SetDlgItemTextW(w,1501,L"Проверьте пароль. Он состоит из 16 символов.");
            SetFocus(GetDlgItem(w,H_CODE));
            return TRUE;
        }
        SetDlgItemTextW(w,H_CODE,L"");
        SendDlgItemMessageW(w,H_CODE,EM_EMPTYUNDOBUFFER,0,0);
        EndDialog(w,IDOK);
        return TRUE;
    }
    return FALSE;
}
static void connect_to(rd_ui *u,int files,const char *password) {
    if (u->sharing || !u->callbacks.on_connect) return;
    rd_connection_info info={0};
    if (!read_address(u,&info)) return;
    rd_network net;
    if(rd_network_load(&net)) {
        SendMessageW(u->share,WM_COMMAND,1116,0);
        if(rd_network_load(&net) || u->sharing)return;
    }
    if(password && strlen(password)<sizeof(info.code))strcpy(info.code,password);
    int ok=DialogBoxParamW(u->hinstance,MAKEINTRESOURCEW(107),u->hwnd,password_proc,(LPARAM)&info)==IDOK;
    if(ok && !u->sharing) {
        info.remember=IsDlgButtonChecked(u->hwnd,H_REMEMBER)==BST_CHECKED;
        u->files_only=info.files_only=files;
        rd_id_label(u->target,info.id);
        u->callbacks.on_connect(info.id,0,&info,u->callbacks.user_data);
    }
    SecureZeroMemory(info.code,sizeof(info.code));
}
static void paste(rd_ui *u) {
    char buf[128]={0};
    if(OpenClipboard(u->hwnd)) {
        HANDLE mem=GetClipboardData(CF_UNICODETEXT);
        const wchar_t *s=mem?GlobalLock(mem):NULL;
        if(s) {
            size_t len=GlobalSize(mem)/sizeof(wchar_t);
            if(wmemchr(s,0,min(len,ARRAYSIZE(buf)))) WideCharToMultiByte(CP_UTF8,0,s,-1,buf,sizeof(buf),NULL,NULL);
            GlobalUnlock(mem);
        }
        CloseClipboard();
    }
    char id[10];
    char *password=strpbrk(buf,"/\r\n");
    if (password) {
        *password++=0;
        password+=strspn(password," \t\r\n");
        password[strcspn(password,"\r\n")]=0;
    }
    if(rd_id_parse(buf,id) || (password&&*password&&!rd_password_valid(password)))
        notify(u,L"Скопируйте ID или приглашение с удалённого компьютера.");
    else {
        rd_home_prefill(u,id,0);
        if(password&&*password)connect_to(u,0,password);
    }
    SecureZeroMemory(buf,sizeof(buf));
}

static int match(rd_ui *u,const rd_connection_info *c,const wchar_t *needle) {
    char valid[10];
    if(c->port||rd_id_parse(c->id,valid))return 0;
    if ((u->tab==0 && !c->last_connected) || (u->tab==1 && !c->favorite)) return 0;
    if(!*needle) return 1;
    wchar_t text[416]={0},name[129]={0};
    MultiByteToWideChar(CP_UTF8,0,c->name,-1,name,129);
    swprintf(text,416,L"%ls %hs",name,c->id);
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text,-1,needle,-1,NULL,NULL,NULL,0)>=0;
}
static int right_width(int w) {return w-LEFT-32;}
static int list_top(int h) {return h<645?365:393;}
static void paint_list(rd_ui *u,rd_paint *p) {
    int w=right_width(p->w),y=list_top(p->h),height=p->h-y-34;
    if(!u->config.show_connection_bar) return;
    rd_box(p,LEFT,y-103,w,1,0,LINE,LINE);
    rd_box(p,LEFT,y-52,w,1,0,LINE,LINE);
    rd_field(p,H_FILTER,LEFT,y-42,w-129,33);
    rd_glyph(p,LEFT+11,y-34,16,0xe721,MUTED);
    if (u->visible_count) {
        for(int i=1;i<u->visible_count;i++)rd_box(p,LEFT,y+45*i,w,1,0,LINE,LINE);
        return;
    }
    const wchar_t *title[]={L"Здесь появятся недавние подключения",L"В избранном пока нет компьютеров",L"Адресная книга пуста"};
    const wchar_t *desc[]={L"При подключении выберите «Запомнить ID».",L"Добавьте компьютер в избранное через меню компьютера.",L"Введите ID выше и нажмите «Добавить»."};
    int mid=y+height/2;
    if (height>=129) {
        int x=LEFT+w/2;
        rd_box(p,x-26,mid-57,52,52,26,SIDE,SIDE);
        rd_glyph(p,x-12,mid-43,24,u->searching?0xe721:u->tab==0?0xe81c:u->tab==1?0xe734:0xe8d4,BRAND);
        mid+=27;
    }
    rd_label(p,LEFT,mid-24,w,23,u->searching?L"Компьютер не найден":title[u->tab],15,600,MUTED,DT_CENTER);
    if(height>=59)rd_label(p,LEFT,mid+1,w,21,u->searching?L"Попробуйте другое имя или ID.":desc[u->tab],13,400,MUTED,DT_CENTER);
}
void rd_home_paint(rd_ui *u,rd_paint *p) {
    int w=right_width(p->w),x=LEFT,small=p->h<645,off=small?-19:0;
    rd_box(p,0,0,p->w+1,p->h+1,0,PAPER,PAPER);
    rd_logo(p,21,15);
    rd_label(p,64,0,245,54,L"Remote Desktop",18,600,INK,0);
    rd_box(p,0,55,p->w,1,0,LINE,LINE);
    rd_label(p,x,TOP+22+off/2,w,34,L"Управление удалённым компьютером",22,600,INK,0);
    rd_field(p,H_ADDRESS,x,TOP+78+off,w,57);
    rd_glyph(p,x+17,TOP+96+off,21,0xe7f4,MUTED);
    rd_box(p,x+w-127,TOP+92+off,1,29,0,LINE,LINE);
    paint_list(u,p);
}

static void position_rows(rd_ui *u,int w,int h) {
    HWND win=u->hwnd;
    int x=LEFT,y=list_top(h),width=right_width(w);
    int show=u->config.show_connection_bar;
    int rows=min(9,max(1,(h-y-34)/45));
    int n=0;
    wchar_t search[81]={0};
    GetDlgItemTextW(win,H_FILTER,search,81);
    u->searching=!!*search;
    for (int i=0;i<u->connection_count;i++) if (match(u,u->connections+i,search)) n++;
    u->page=min(u->page,n?(n-1)/rows:0);
    int pages=n>rows;
    rd_place(win,H_BACK,x+width-78,y-96,35,34);
    rd_place(win,H_NEXT,x+width-37,y-96,35,34);
    for (int id=H_RECENT;id<=H_ADD;id++)visible(u,id,show);
    visible(u,H_BACK,show&&pages);visible(u,H_NEXT,show&&pages);
    EnableWindow(part(u,H_BACK),u->page>0);
    EnableWindow(part(u,H_NEXT),n>rows*(u->page+1));
    int skip=rows*u->page;
    u->visible_count=0;
    for (int i=0;i<u->connection_count && u->visible_count<rows;i++) {
        rd_connection_info *c=u->connections+i;
        if(!match(u,c,search) || skip-->0) continue;
        int j=u->visible_count++;
        u->visible[j]=i;
        wchar_t label[450],name[129]={0},host[280];
        MultiByteToWideChar(CP_UTF8,0,c->name,-1,name,129);
        rd_id_label(host,c->id);
        if(!*name || !strcmp(c->name,c->id)) wcscpy(label,host);
        else swprintf(label,450,L"%ls     ·     %ls",name,host);
        SetDlgItemTextW(win,H_ITEM+j,label);
        rd_style(part(u,H_ITEM+j),RD_PLAIN,c->favorite?0xe735:0xe7f4,PAPER);
        rd_place(win,H_ITEM+j,x,y+45*j+1,width-46,42);
        rd_place(win,H_MORE+j,x+width-41,y+45*j+3,39,37);
    }
    for (int i=0;i<9;i++) {
        visible(u,H_ITEM+i,show&&i<u->visible_count);
        visible(u,H_MORE+i,show&&i<u->visible_count);
    }
}
void rd_home_layout(rd_ui *u,int w,int h) {
    HWND win=u->hwnd;
    int on=u->state==RD_UI_STATE_DISCONNECTED||u->state==RD_UI_STATE_ERROR;
    for(int id=H_ADDRESS;id<H_LAST;id++)if(part(u,id))visible(u,id,on);
    visible(u,RD_UI_BTN_CONNECT,on);
    ShowWindow(u->share,on?SW_SHOWNA:SW_HIDE);
    if(!on) {
        for(int i=0;i<9;i++) {visible(u,H_ITEM+i,0);visible(u,H_MORE+i,0);}
        return;
    }
    int x=LEFT,d=TOP+(h<645?-19:0),width=right_width(w),y=list_top(h);
    rd_place(win,H_HOST,0,TOP,RD_SHARE_WIDTH,h-TOP-32);
    rd_place(win,H_NEW,w-287,10,135,35);
    rd_place(win,RD_UI_BTN_SETTINGS,w-146,10,127,35);
    rd_place(win,H_ADDRESS,x+54,d+92,width-193,31);
    rd_place(win,H_PASTE,x+width-117,d+89,108,35);
    rd_place(win,H_REMEMBER,x,d+165,145,30);
    rd_place(win,H_FILES,x+width-353,d+159,177,41);
    rd_place(win,RD_UI_BTN_CONNECT,x+width-165,d+159,165,41);
    rd_place(win,H_RECENT,x,y-102,112,50);
    rd_place(win,H_STARS,x+125,y-102,122,50);
    rd_place(win,H_BOOK,x+258,y-102,155,50);
    rd_place(win,H_FILTER,x+36,y-36,width-177,21);
    rd_place(win,H_ADD,x+width-116,y-42,116,33);
    const wchar_t icons[]={0xe81c,0xe734,0xe8d4};
    for(int i=0;i<3;i++) rd_style(part(u,H_RECENT+i),i==u->tab?RD_SELECTED:RD_TAB,icons[i],PAPER);
    EnableWindow(part(u,H_FILES),!u->sharing);
    EnableWindow(part(u,RD_UI_BTN_CONNECT),!u->sharing);
    position_rows(u,w,h);
}
void rd_home_refresh(rd_ui *u) {
    RECT rc;
    GetClientRect(u->hwnd,&rc);
    rd_home_layout(u,rd_units(u->hwnd,rc.right),rd_units(u->hwnd,rc.bottom));
    InvalidateRect(u->hwnd,NULL,FALSE);
}
static void new_window(rd_ui *u) {
    wchar_t path[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH);
    if(!n || n>=MAX_PATH || (INT_PTR)ShellExecuteW(u->hwnd,L"open",path,L"--outgoing",NULL,SW_SHOWNORMAL)<=32)
        notify(u,L"Не удалось открыть второе окно.");
}
static void rename_entry(rd_ui *u,rd_connection_info *c) {
    wchar_t alias[43]={0};
    if(!rd_prompt(u->hwnd,L"Адресная книга",L"Как назвать этот компьютер?",alias,42)) return;
    if(wcspbrk(alias,L"\r\n\t") || !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,alias,-1,
        c->name,sizeof(c->name),NULL,NULL)) { notify(u,L"Проверьте имя компьютера.");return; }
    ui_save_connections(u);
}
static void entry_menu(rd_ui *u,int index,int button) {
    rd_connection_info *c=&u->connections[index];
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,1,c->favorite?L"Убрать из избранного":L"В избранное");
    AppendMenuW(menu,MF_STRING,2,L"Переименовать");
    AppendMenuW(menu,MF_STRING,3,L"Скопировать ID");
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING,4,L"Удалить из адресной книги");
    RECT rect;
    GetWindowRect(part(u,button),&rect);
    int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,rect.right,rect.bottom,0,u->hwnd,NULL);
    DestroyMenu(menu);
    if(id==1){c->favorite=!c->favorite;ui_save_connections(u);}
    if(id==2)rename_entry(u,c);
    if(id==3) {
        wchar_t text[280];
        rd_id_label(text,c->id);
        notify(u,rd_clip_set(u->hwnd,text)?L"Не удалось скопировать ID.":L"ID скопирован");
    }
    if(id==4 && MessageBoxW(u->hwnd,L"Удалить компьютер из адресной книги?",L"Адресная книга",
            MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES)rd_ui_remove_connection(u,c->id);
    rd_home_refresh(u);
}
int rd_home_command(rd_ui *u,int id,int event) {
    HWND w=u->hwnd;
    if(u->state!=RD_UI_STATE_DISCONNECTED && u->state!=RD_UI_STATE_ERROR) return 0;
    if(id==H_NEW) new_window(u);
    else if(id==H_FILTER && event==EN_CHANGE) {
        u->page=0;rd_home_refresh(u);
    } else if(id==H_PASTE) paste(u);
    else if(id==H_FILES || id==RD_UI_BTN_CONNECT) connect_to(u,id==H_FILES,NULL);
    else if(id>=H_RECENT && id<=H_BOOK) {
        u->tab=id-H_RECENT;
        u->page=0;
        SetDlgItemTextW(w,H_FILTER,L"");
        rd_home_refresh(u);
    } else if(id==H_NEXT || id==H_BACK) {
        u->page=max(0,u->page+(id==H_NEXT?1:-1));rd_home_refresh(u);
    } else if(id>=H_ITEM && id<H_ITEM+u->visible_count) {
        rd_connection_info *c=u->connections+u->visible[id-H_ITEM];
        rd_home_prefill(u,c->host,c->port);
        CheckDlgButton(w,H_REMEMBER,BST_CHECKED);
        notify(u,L"ID выбран. Нажмите «Подключиться».");
    } else if(id>=H_MORE && id<H_MORE+u->visible_count) entry_menu(u,u->visible[id-H_MORE],id);
    else if(id==H_ADD) {
        rd_connection_info c={0};
        if(!read_address(u,&c)) return 1;
        c.remember=1;
        c.favorite=u->tab==1;
        for(int i=0;i<u->connection_count;i++) {
            if(!_stricmp(u->connections[i].host,c.host)&&u->connections[i].port==c.port){
                notify(u,L"Этот ID уже есть в адресной книге.");return 1;
            }
        }
        if(rd_ui_add_connection(u,&c))notify(u,L"Не удалось добавить компьютер.");
        else {
            notify(u,L"Компьютер добавлен в адресную книгу.");
            rd_home_command(u,c.favorite?H_STARS:H_BOOK,0);
        }
    } else return 0;
    return 1;
}
