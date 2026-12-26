#ifndef UNICODE
#define UNICODE
#endif
#include "rd_window.h"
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
static HWND input(rd_ui *u,int id,const wchar_t *label,const wchar_t *hint,int limit,DWORD style) {
    HWND h=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL|style,
        0,0,1,1,u->hwnd,(HMENU)(INT_PTR)id,u->hinstance,NULL);
    rd_edit(h,hint,limit);
    (void)label;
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
    input(u,H_ADDRESS,L"Адрес",L"IP или имя компьютера",365,0);
    input(u,H_PORT,L"Порт",NULL,5,ES_NUMBER);
    input(u,H_CODE,L"Одноразовый код",L"Введите код",63,ES_PASSWORD);
    rd_button(w,H_EYE,L"",RD_QUIET,0xe890);
    rd_button(w,H_PASTE,L"Вставить приглашение",RD_QUIET,0xe77f);
    HWND remember=CreateWindowExW(0,L"BUTTON",L"Запомнить адрес",WS_CHILD|WS_TABSTOP|WS_VISIBLE|BS_AUTOCHECKBOX,
        0,0,0,0,w,(HMENU)H_REMEMBER,u->hinstance,NULL);
    rd_style(remember,RD_PLAIN,0,PAPER);
    rd_button(w,H_FILES,L"Файлы",RD_SECONDARY,0xe8b7);
    rd_button(w,RD_UI_BTN_CONNECT,L"Подключиться",RD_PRIMARY,0xe72a);
    create_tabs(u);
    input(u,H_FILTER,L"Поиск",L"Поиск",80,0);
    rd_textfont(part(u,H_FILTER),14,400);
    rd_button(w,H_ADD,L"Добавить",RD_SECONDARY,0xe710);
    rd_button(w,H_BACK,L"",RD_QUIET,0xe76b);
    rd_button(w,H_NEXT,L"",RD_QUIET,0xe76c);
    for (int i=0;i<9;++i) {
        rd_button(w,H_ITEM+i,L"",RD_PLAIN,0xe7f4);
        rd_button(w,H_MORE+i,L"",RD_QUIET,0xe712);
    }
    SendMessageW(part(u,H_CODE),EM_SETPASSWORDCHAR,0x2022,0);
    rd_home_prefill(u,NULL,21117);
}
void rd_home_prefill(rd_ui *u,const char *address,uint16_t port) {
    u->editing=1;
    SetDlgItemTextA(u->hwnd,H_ADDRESS,address?address:"");
    SetDlgItemInt(u->hwnd,H_PORT,port?port:21117,FALSE);
    SetDlgItemTextW(u->hwnd,H_CODE,L"");
    u->editing=0;
    SetFocus(part(u,address&&*address?H_CODE:H_ADDRESS));
}
static int read_address(rd_ui *u,rd_connection_info *out) {
    char value[370],port[10];
    GetDlgItemTextA(u->hwnd,H_ADDRESS,value,sizeof(value));
    GetDlgItemTextA(u->hwnd,H_PORT,port,sizeof(port));
    if(!value[0] || strlen(value)>=sizeof(out->host) || strpbrk(value," \t:\r\n/\\")) {
        notify(u,L"Введите IPv4-адрес или имя удалённого компьютера.");
        SetFocus(part(u,H_ADDRESS));return 0;
    }
    if(rd_pair_port(port,&out->port)) {
        notify(u,L"Укажите номер порта от 1 до 65535.");
        SetFocus(part(u,H_PORT));return 0;
    }
    strcpy(out->host,value);
    snprintf(out->id,sizeof(out->id),"%.55s:%u",out->host,out->port);
    snprintf(out->name,sizeof(out->name),"%.108s:%u",out->host,out->port);
    return 1;
}
static int parse_paste(rd_ui *u,char *s) {
    char *space=strpbrk(s," \r\n\t");
    if (space) {
        *space++=0;
        space+=strspn(space," \r\n\t");
        space[strcspn(space,"\r\n")]=0;
    }
    char *colon=strchr(s,':');
    if (!colon) return 0;
    *colon++=0;
    uint16_t port;
    if (!*s || strlen(s)>253 || strpbrk(s," /\\") || rd_pair_port(colon,&port)) return 0;
    unsigned char key[16];
    char room[9];
    if(space && (strlen(space)>63 || rd_invitation_parse(space,room,key))) {
        SecureZeroMemory(key,sizeof(key)); return 0;
    }
    SecureZeroMemory(key,sizeof(key));
    rd_home_prefill(u,s,port);
    if(space) SetDlgItemTextA(u->hwnd,H_CODE,space);
    notify(u,space?L"Приглашение вставлено. Проверьте адрес перед подключением.":L"Введите одноразовый код.");
    return 1;
}
static void paste(rd_ui *u) {
    char buf[370]={0};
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
    if(!parse_paste(u,buf)) notify(u,L"Скопируйте приглашение целиком на удалённом ПК.");
    SecureZeroMemory(buf,sizeof(buf));
}
static void connect_to(rd_ui *u,int files) {
    if (u->sharing || !u->callbacks.on_connect) return;
    rd_connection_info info={0};
    if (!read_address(u,&info)) return;
    unsigned char key[16];char room[9];
    GetDlgItemTextA(u->hwnd,H_CODE,info.code,sizeof(info.code));
    int bad=rd_invitation_parse(info.code,room,key);
    SecureZeroMemory(key,sizeof(key));
    if(bad) {
        notify(u,L"Проверьте одноразовый код с удалённого компьютера.");
        SetFocus(part(u,H_CODE));
    } else {
        info.remember=IsDlgButtonChecked(u->hwnd,H_REMEMBER)==BST_CHECKED;
        u->files_only=info.files_only=files;
        swprintf(u->target,270,L"%hs:%u",info.host,info.port);
        SetDlgItemTextW(u->hwnd,H_CODE,L"");
        SendMessageW(part(u,H_CODE),EM_EMPTYUNDOBUFFER,0,0);
        SendMessageW(part(u,H_ADDRESS),EM_EMPTYUNDOBUFFER,0,0);
        if(u->show_code) rd_home_command(u,H_EYE,0);
        u->callbacks.on_connect(info.host,info.port,&info,u->callbacks.user_data);
    }
    SecureZeroMemory(info.code,sizeof(info.code));
}

static int match(rd_ui *u,const rd_connection_info *c,const wchar_t *needle) {
    if ((u->tab==0 && !c->last_connected) || (u->tab==1 && !c->favorite)) return 0;
    if(!*needle) return 1;
    wchar_t text[416]={0},name[129]={0};
    MultiByteToWideChar(CP_UTF8,0,c->name,-1,name,129);
    swprintf(text,416,L"%ls %hs:%u",name,c->host,c->port);
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text,-1,needle,-1,NULL,NULL,NULL,0)>=0;
}
static int right_width(int w) {return w-LEFT-32;}
static int list_top(int h) {return h<645?426:451;}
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
    const wchar_t *desc[]={L"При подключении выберите «Запомнить адрес».",L"Добавьте компьютер в избранное через меню адреса.",L"Введите адрес и порт выше и нажмите «Добавить»."};
    int mid=y+height/2;
    if (height>=129) {
        int x=LEFT+w/2;
        rd_box(p,x-26,mid-57,52,52,26,SIDE,SIDE);
        rd_glyph(p,x-12,mid-43,24,u->searching?0xe721:u->tab==0?0xe81c:u->tab==1?0xe734:0xe8d4,BRAND);
        mid+=27;
    }
    rd_label(p,LEFT,mid-24,w,23,u->searching?L"Компьютер не найден":title[u->tab],15,600,MUTED,DT_CENTER);
    if(height>=59)rd_label(p,LEFT,mid+1,w,21,u->searching?L"Попробуйте другое имя или адрес.":desc[u->tab],13,400,MUTED,DT_CENTER);
}
void rd_home_paint(rd_ui *u,rd_paint *p) {
    int w=right_width(p->w),x=LEFT,small=p->h<645,off=small?-19:0;
    rd_box(p,0,0,p->w+1,p->h+1,0,PAPER,PAPER);
    rd_logo(p,21,15);
    rd_label(p,64,0,245,54,L"Remote Desktop",18,600,INK,0);
    rd_box(p,0,55,p->w,1,0,LINE,LINE);
    rd_label(p,x,TOP+19+off/2,w,34,L"Удалённый компьютер",23,600,INK,0);
    rd_label(p,x,TOP+64+off,w-104,20,L"Адрес компьютера",14,600,MUTED,0);
    rd_label(p,x+w-90,TOP+64+off,90,20,L"Порт",14,600,MUTED,0);
    rd_field(p,H_ADDRESS,x,TOP+91+off,w-102,43);
    rd_glyph(p,x+14,TOP+104+off,17,0xe7f4,MUTED);
    rd_field(p,H_PORT,x+w-90,TOP+91+off,90,43);
    rd_label(p,x,TOP+149+off,w-200,22,L"Одноразовый код",14,600,MUTED,0);
    rd_field(p,H_CODE,x,TOP+177+off,w,43);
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
        swprintf(host,280,L"%hs:%u",c->host,c->port);
        if(!*name || !wcscmp(host,name)) wcscpy(label,host);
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
    for(int id=H_ADDRESS;id<H_LAST;id++)visible(u,id,on);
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
    rd_place(win,H_ADDRESS,x+42,d+101,width-156,25);
    rd_place(win,H_PORT,x+width-78,d+101,66,25);
    rd_place(win,H_PASTE,x+width-197,d+143,197,31);
    rd_place(win,H_CODE,x+13,d+187,width-63,25);
    rd_place(win,H_EYE,x+width-39,d+182,34,32);
    rd_place(win,H_REMEMBER,x,d+239,157,30);
    rd_place(win,H_FILES,x+width-276,d+234,100,40);
    rd_place(win,RD_UI_BTN_CONNECT,x+width-165,d+234,165,40);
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
    if(!n || n>=MAX_PATH || (INT_PTR)ShellExecuteW(u->hwnd,L"open",path,NULL,NULL,SW_SHOWNORMAL)<=32)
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
    AppendMenuW(menu,MF_STRING,3,L"Скопировать адрес");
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
        swprintf(text,280,L"%hs:%u",c->host,c->port);
        notify(u,rd_clip_set(u->hwnd,text)?L"Не удалось скопировать адрес.":L"Адрес скопирован");
    }
    if(id==4 && MessageBoxW(u->hwnd,L"Удалить сохранённый адрес этого компьютера?",L"Адресная книга",
            MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES)rd_ui_remove_connection(u,c->id);
    rd_home_refresh(u);
}
int rd_home_command(rd_ui *u,int id,int event) {
    HWND w=u->hwnd;
    if(u->state!=RD_UI_STATE_DISCONNECTED && u->state!=RD_UI_STATE_ERROR) return 0;
    if(id==H_NEW) new_window(u);
    else if(id==H_ADDRESS && event==EN_CHANGE && !u->editing) {
        char buf[370]={0};
        GetDlgItemTextA(w,id,buf,sizeof(buf));
        if(strchr(buf,':')&&strpbrk(buf," \t\r\n"))parse_paste(u,buf);
        SecureZeroMemory(buf,sizeof(buf));
    } else if(id==H_FILTER && event==EN_CHANGE) {
        u->page=0;rd_home_refresh(u);
    } else if(id==H_EYE) {
        u->show_code=!u->show_code;
        SendMessageW(part(u,H_CODE),EM_SETPASSWORDCHAR,u->show_code?0:0x2022,0);
        rd_style(part(u,H_EYE),RD_QUIET,u->show_code?0xed1a:0xe890,PAPER);
        InvalidateRect(part(u,H_CODE),NULL,TRUE);
        SetFocus(part(u,H_CODE));
    } else if(id==H_PASTE) paste(u);
    else if(id==H_FILES || id==RD_UI_BTN_CONNECT) connect_to(u,id==H_FILES);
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
        notify(u,L"Адрес выбран. Введите новый код.");
    } else if(id>=H_MORE && id<H_MORE+u->visible_count) entry_menu(u,u->visible[id-H_MORE],id);
    else if(id==H_ADD) {
        rd_connection_info c={0};
        if(!read_address(u,&c)) return 1;
        c.remember=1;
        c.favorite=u->tab==1;
        for(int i=0;i<u->connection_count;i++) {
            if(!_stricmp(u->connections[i].host,c.host)&&u->connections[i].port==c.port){
                notify(u,L"Этот адрес уже есть в адресной книге.");return 1;
            }
        }
        if(rd_ui_add_connection(u,&c))notify(u,L"Не удалось добавить адрес.");
        else {
            notify(u,L"Адрес добавлен в адресную книгу.");
            rd_home_command(u,c.favorite?H_STARS:H_BOOK,0);
        }
    } else return 0;
    return 1;
}
