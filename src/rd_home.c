#ifndef UNICODE
#define UNICODE
#endif
#include "rd_window.h"
#include "rd_identity.h"
#include "rd_pair.h"
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>
#include <time.h>

#define LEFT 24
#define TOP 88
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
    rd_button(w,H_NEW,L"Новая вкладка",RD_QUIET,0xe710);
    rd_button(w,RD_UI_BTN_SETTINGS,L"Настройки",RD_PLAIN,0xe713);
    input(u,H_ADDRESS,L"Введите ID удалённого компьютера",25,0);
    rd_textfont(part(u,H_ADDRESS),16,400);
    rd_button(w,H_PASTE,L"Вставить",RD_QUIET,0xe77f);
    HWND remember=CreateWindowExW(0,L"BUTTON",L"Запомнить ID",WS_CHILD|WS_TABSTOP|WS_VISIBLE|BS_AUTOCHECKBOX,
        0,0,0,0,w,(HMENU)H_REMEMBER,u->hinstance,NULL);
    rd_style(remember,RD_PLAIN,0,PAPER);
    rd_button(w,H_FILES,L"Файлы",RD_SECONDARY,0xe8b7);
    rd_button(w,H_PASSWORD,L"По паролю",RD_SECONDARY,0xe72e);
    rd_button(w,RD_UI_BTN_CONNECT,L"Подключиться",RD_PRIMARY,0xe72a);
    create_tabs(u);
    input(u,H_FILTER,L"ID, имя или группа",80,0);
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
typedef struct { rd_ui *ui; rd_connection_info *info; } password_args;

static void clear_password_field(HWND w) {
    SetDlgItemTextW(w,H_CODE,L"");
    SendDlgItemMessageW(w,H_CODE,EM_EMPTYUNDOBUFFER,0,0);
}

void rd_ui_close_password(rd_ui *u,int accepted) {
    HWND w=u->password_prompt;
    if(!w)return;
    clear_password_field(w);
    if(!accepted){EndDialog(w,IDCANCEL);return;}
    /* A decision arrived while the user was typing. Keep the dialog in
       front so the remaining password keystrokes cannot reach the peer. */
    EnableWindow(GetDlgItem(w,H_CODE),FALSE);
    ShowWindow(GetDlgItem(w,H_CODE),SW_HIDE);
    ShowWindow(GetDlgItem(w,H_EYE),SW_HIDE);
    ShowWindow(GetDlgItem(w,3008),SW_HIDE);
    ShowWindow(GetDlgItem(w,IDCANCEL),SW_HIDE);
    SetDlgItemTextW(w,1501,L"Владелец уже разрешил подключение.");
    SetDlgItemTextW(w,IDOK,L"К сеансу");
    SetFocus(GetDlgItem(w,IDOK));
}

static INT_PTR CALLBACK password_proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    INT_PTR color=rd_colors(m,a,b,PAPER);
    if(color)return color;
    if(m==WM_INITDIALOG) {
        password_args *args=(password_args*)b;
        rd_connection_info *c=args->info;
        args->ui->password_prompt=w;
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
        rd_style(GetDlgItem(w,3008),RD_PLAIN,0,PAPER);
        rd_textfont(GetDlgItem(w,H_CODE),17,500);
        SendDlgItemMessageW(w,H_CODE,EM_SETLIMITTEXT,96,0);
        wchar_t value[193]={0};
        if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,c->code,-1,value,ARRAYSIZE(value)))
            SetDlgItemTextW(w,H_CODE,value);
        SecureZeroMemory(value,sizeof(value));
        SetFocus(GetDlgItem(w,H_CODE));
        return FALSE;
    }
    if(m==WM_CLOSE || (m==WM_COMMAND && LOWORD(a)==IDCANCEL)) {
        clear_password_field(w);
        EndDialog(w,IDCANCEL);return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==H_EYE) {
        SendDlgItemMessageW(w,H_CODE,EM_SETPASSWORDCHAR,IsDlgButtonChecked(w,H_EYE)?0:0x2022,0);
        InvalidateRect(GetDlgItem(w,H_CODE),NULL,TRUE);
        return TRUE;
    }
    if(m==WM_COMMAND&&LOWORD(a)==H_CODE&&HIWORD(a)==EN_CHANGE) {
        /* Only passwords shaped exactly like a one-time code need a choice. */
        wchar_t value[100]={0};
        char input[193]={0};
        GetDlgItemTextW(w,H_CODE,value,ARRAYSIZE(value));
        int ambiguous=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value,-1,input,sizeof(input),NULL,NULL)
            &&rd_password_valid(input);
        SecureZeroMemory(value,sizeof(value));
        SecureZeroMemory(input,sizeof(input));
        if(!ambiguous)CheckDlgButton(w,3008,BST_UNCHECKED);
        ShowWindow(GetDlgItem(w,3008),ambiguous?SW_SHOWNA:SW_HIDE);
        return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==IDOK) {
        password_args *args=(password_args*)GetWindowLongPtrW(w,GWLP_USERDATA);
        rd_connection_info *c=args->info;
        if(!IsWindowEnabled(GetDlgItem(w,H_CODE))){EndDialog(w,IDCANCEL);return TRUE;}
        wchar_t wide[100]={0};
        GetDlgItemTextW(w,H_CODE,wide,100);
        int converted=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,-1,c->code,sizeof(c->code),NULL,NULL);
        SecureZeroMemory(wide,sizeof(wide));
        c->login_method=converted?rd_password_method(c->code,IsDlgButtonChecked(w,3008)):-1;
        if(c->login_method<0) {
            SecureZeroMemory(c->code,sizeof(c->code));
            SetDlgItemTextW(w,1501,L"Нужно от 8 символов без учёта пробелов");
            SetFocus(GetDlgItem(w,H_CODE));
            return TRUE;
        }
        clear_password_field(w);
        EndDialog(w,IDOK);
        return TRUE;
    }
    return FALSE;
}
int rd_ui_prompt_password(rd_ui *u,rd_connection_info *info) {
    if(u->password_prompt)return 0;
    password_args args={u,info};
    INT_PTR rc=DialogBoxParamW(u->hinstance,MAKEINTRESOURCEW(107),u->hwnd,password_proc,(LPARAM)&args);
    u->password_prompt=NULL;
    return rc==IDOK;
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
    if(!password&&!files)info.login_method=RD_REQUEST;
    int ok=info.login_method==RD_REQUEST || rd_ui_prompt_password(u,&info);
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
    wchar_t group[65]={0};
    MultiByteToWideChar(CP_UTF8,0,c->group,-1,group,65);
    swprintf(text,416,L"%ls %hs %ls",name,c->id,group);
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text,-1,needle,-1,NULL,NULL,NULL,0)>=0;
}
static int list_top(int height) { return height<640?340:364; }
static int tiles(int w) {return min(6,max(1,(w-36)/234));}
void rd_home_paint(rd_ui *u,rd_paint *p) {
    int w=p->w,h=p->h,y=list_top(h);
    rd_box(p,0,0,w+1,h+1,0,PAPER,PAPER);
    rd_box(p,0,0,w,38,0,SIDE,SIDE);
    rd_logo(p,10,6);
    rd_label(p,50,0,140,37,L"Remote Desktop",15,600,INK,0);
    rd_tabs_paint(u,p,1);
    if(u->sharing)return;
    COLORREF state=IsWindowEnabled(GetDlgItem(u->share,1118))?GREEN:MUTED;
    rd_box(p,16,57,12,12,6,state,state);
    rd_field(p,H_ADDRESS,39,44,w-560,38);
    if(!u->config.show_connection_bar)return;
    rd_box(p,LEFT,y-16,w-48,1,0,LINE,LINE);
    rd_field(p,H_FILTER,w-452,y-59,245,34);
    rd_glyph(p,w-441,y-50,16,0xe721,MUTED);
    if(!u->visible_count) {
        const wchar_t *title=u->searching?L"Компьютер не найден":u->tab==0?L"Недавние сеансы":u->tab==1?L"Избранные компьютеры":L"Адресная книга";
        rd_label(p,LEFT,y,w-48,27,title,15,600,MUTED,0);
        const wchar_t *labels[]={L"Подключение по ID",L"Доступ к этому ПК",L"Передача файлов"};
        const wchar_t *line1[]={L"Введите ID в верхней строке.",L"Нажмите «Пригласить».",L"Для обмена без показа экрана"};
        const wchar_t *line2[]={L"Сверьте код или войдите по паролю.",L"Отправьте данные лично.",L"нажмите «Файлы»."};
        int bw=(w-76)/3;
        for(int i=0;i<3;i++) {
            int x=LEFT+i*(bw+14);
            COLORREF shade=i==0?RGB(207,53,60):i==1?PAPER:RGB(48,103,179);
            COLORREF fg=i==1?INK:RGB(255,255,255);
            rd_box(p,x,y+38,bw,144,6,shade,i==1?LINE:shade);
            rd_glyph(p,x+18,y+54,22,i==0?0xe7f4:i==1?0xe72e:0xe8b7,fg);
            rd_label(p,x+18,y+86,bw-32,26,labels[i],17,600,fg,0);
            rd_label(p,x+18,y+118,bw-29,23,line1[i],14,400,fg,0);
            rd_label(p,x+18,y+140,bw-29,23,line2[i],14,400,fg,0);
        }
    }
}

static void position_rows(rd_ui *u,int w,int h) {
    HWND win=u->hwnd;
    int row=u->config.compact_book?50:155;
    int y=list_top(h),cols=u->config.compact_book?1:tiles(w),tw=(w-36)/cols;
    int show=u->config.show_connection_bar;
    int rows=min(9,cols*max(1,(h-y-34)/row));
    int n=0;
    wchar_t search[81]={0};
    GetDlgItemTextW(win,H_FILTER,search,81);
    u->searching=!!*search;
    for(int i=0;i<u->connection_count;i++)if(match(u,u->connections+i,search))n++;
    u->page=min(u->page,n?(n-1)/rows:0);
    rd_place(win,H_BACK,w-97,y-59,34,34);
    rd_place(win,H_NEXT,w-58,y-59,34,34);
    for(int id=H_RECENT;id<=H_ADD;id++)visible(u,id,show);
    visible(u,H_BACK,show&&n>rows);visible(u,H_NEXT,show&&n>rows);
    EnableWindow(part(u,H_BACK),u->page>0);
    EnableWindow(part(u,H_NEXT),n>rows*(u->page+1));
    int skip=rows*u->page;
    u->visible_count=0;
    for(int i=0;i<u->connection_count && u->visible_count<rows;i++) {
        rd_connection_info *c=u->connections+i;
        if(!match(u,c,search) || skip-->0)continue;
        int j=u->visible_count++;
        u->visible[j]=i;
        wchar_t label[150],name[129]={0},host[16];
        MultiByteToWideChar(CP_UTF8,0,c->name,-1,name,129);
        rd_id_label(host,c->id);
        if(!*name || !strcmp(c->name,c->id))wcscpy(label,host);
        else swprintf(label,150,L"%ls · %.20ls",host,name);
        if(*c->group){
            wchar_t group[65]={0};
            MultiByteToWideChar(CP_UTF8,0,c->group,-1,group,65);
            size_t len=wcslen(label);
            swprintf(label+len,150-len,L"  /  %.24ls",group);
        }
        int x=LEFT+(j%cols)*tw,top=y+(j/cols)*row;
        SetDlgItemTextW(win,H_ITEM+j,label);
        rd_style(part(u,H_ITEM+j),u->config.compact_book?RD_SECONDARY:RD_DEVICE,c->favorite?0xe735:0xe7f4,PAPER);
        rd_device_tile(part(u,H_ITEM+j),c->id,rd_tabs_online(win,c->id),c->last_connected,u->config.show_previews);
        rd_place(win,H_ITEM+j,x,top,tw-(u->config.compact_book?58:12),u->config.compact_book?43:112);
        rd_place(win,H_MORE+j,x+tw-49,top+(u->config.compact_book?7:113),36,28);
    }
    for(int i=0;i<9;i++) {
        visible(u,H_ITEM+i,show&&i<u->visible_count);
        visible(u,H_MORE+i,show&&i<u->visible_count);
    }
}
void rd_home_layout(rd_ui *u,int w,int h) {
    HWND win=u->hwnd;
    int home=u->state==RD_UI_STATE_DISCONNECTED||u->state==RD_UI_STATE_ERROR;
    int on=home&&!u->sharing;
    for(int id=H_ADDRESS;id<H_LAST;id++)if(part(u,id))visible(u,id,on);
    visible(u,RD_UI_BTN_CONNECT,on);
    visible(u,H_NEW,1);
    rd_tabs_layout(u,w,home);
    ShowWindow(u->share,home?SW_SHOWNA:SW_HIDE);
    if(home) {
        rd_place(win,H_HOST,0,u->sharing?39:TOP,w,u->sharing?h-72:183);
        rd_place(win,RD_UI_BTN_SETTINGS,w-141,3,125,31);
    }
    if(!on) {
        for(int i=0;i<9;i++) {visible(u,H_ITEM+i,0);visible(u,H_MORE+i,0);}
        return;
    }
    int y=list_top(h);
    rd_place(win,H_ADDRESS,50,51,w-582,24);
    rd_place(win,H_PASTE,w-515,45,104,36);
    rd_place(win,H_FILES,w-406,45,96,36);
    rd_place(win,H_PASSWORD,w-304,45,127,36);
    rd_place(win,RD_UI_BTN_CONNECT,w-171,45,148,36);
    rd_place(win,H_REMEMBER,w-305,5,148,27);
    rd_place(win,H_RECENT,17,y-66,120,49);
    rd_place(win,H_STARS,140,y-66,124,49);
    rd_place(win,H_BOOK,265,y-66,152,49);
    rd_place(win,H_FILTER,w-418,y-53,198,21);
    rd_place(win,H_ADD,w-201,y-59,101,34);
    const wchar_t icons[]={0xe81c,0xe734,0xe8d4};
    for(int i=0;i<3;i++)rd_style(part(u,H_RECENT+i),i==u->tab?RD_SELECTED:RD_TAB,icons[i],PAPER);
    position_rows(u,w,h);
}
void rd_home_refresh(rd_ui *u) {
    if(rd_settings_visible(u))return;
    RECT rc;
    GetClientRect(u->hwnd,&rc);
    rd_home_layout(u,rd_units(u->hwnd,rc.right),rd_units(u->hwnd,rc.bottom));
    InvalidateRect(u->hwnd,NULL,FALSE);
}
static void rename_entry(rd_ui *u,rd_connection_info *c) {
    wchar_t alias[43]={0};
    if(!rd_prompt(u->hwnd,L"Адресная книга",L"Как назвать этот компьютер?",alias,42)) return;
    if(wcspbrk(alias,L"\r\n\t") || !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,alias,-1,
        c->name,sizeof(c->name),NULL,NULL)) { notify(u,L"Проверьте имя компьютера.");return; }
    if(rd_contact_change(u,c,RD_CONTACT_NAME))notify(u,L"Не удалось сохранить имя.");
}
static void group_entry(rd_ui *u,rd_connection_info *c){
    wchar_t value[65]={0};
    MultiByteToWideChar(CP_UTF8,0,c->group,-1,value,65);
    if(!rd_prompt(u->hwnd,L"Группа устройств",L"Название группы, например «Офис»",value,63))return;
    if(wcspbrk(value,L"\r\n\t")||!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value,-1,
        c->group,sizeof(c->group),NULL,NULL)){notify(u,L"Проверьте длину названия группы.");return;}
    if(rd_contact_change(u,c,RD_CONTACT_GROUP))notify(u,L"Не удалось сохранить группу.");
}
static void entry_menu(rd_ui *u,int index,int button) {
    rd_connection_info *c=&u->connections[index];
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,1,c->favorite?L"Убрать из избранного":L"В избранное");
    AppendMenuW(menu,MF_STRING,2,L"Переименовать");
    AppendMenuW(menu,MF_STRING,6,*c->group?L"Изменить группу":L"Добавить в группу");
    if(*c->group){
        AppendMenuW(menu,MF_STRING,7,L"Показать эту группу");
        AppendMenuW(menu,MF_STRING,8,L"Убрать из группы");
    }
    AppendMenuW(menu,MF_STRING,3,L"Скопировать ID");
    if(rd_preview_stamp(c->id))AppendMenuW(menu,MF_STRING,5,L"Удалить миниатюру");
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING,4,L"Удалить из адресной книги");
    RECT rect;
    GetWindowRect(part(u,button),&rect);
    int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,rect.right,rect.bottom,0,u->hwnd,NULL);
    DestroyMenu(menu);
    if(id==1){c->favorite=!c->favorite;if(rd_contact_change(u,c,RD_CONTACT_FAVORITE))notify(u,L"Не удалось сохранить избранное.");}
    if(id==2)rename_entry(u,c);
    if(id==6)group_entry(u,c);
    if(id==8){
        c->group[0]=0;
        if(rd_contact_change(u,c,RD_CONTACT_GROUP))notify(u,L"Не удалось сохранить группу.");
    }
    if(id==7){
        wchar_t value[65]={0};
        MultiByteToWideChar(CP_UTF8,0,c->group,-1,value,65);
        u->tab=2;u->page=0;SetDlgItemTextW(u->hwnd,H_FILTER,value);
    }
    if(id==3) {
        wchar_t text[280];
        rd_id_label(text,c->id);
        notify(u,rd_clip_set(u->hwnd,text)?L"Не удалось скопировать ID.":L"ID скопирован");
    }
    if(id==5){rd_preview_remove(c->id);rd_tabs_reload(u->hwnd);}
    if(id==4 && MessageBoxW(u->hwnd,L"Удалить компьютер из адресной книги?",L"Адресная книга",
            MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES){
        rd_preview_remove(c->id);rd_ui_remove_connection(u,c->id);
    }
    rd_home_refresh(u);
}
int rd_home_command(rd_ui *u,int id,int event) {
    HWND w=u->hwnd;
    if(id==H_NEW) {rd_tabs_new(u);return 1;}
    if(u->state!=RD_UI_STATE_DISCONNECTED && u->state!=RD_UI_STATE_ERROR) return 0;
    if(id==H_FILTER && event==EN_CHANGE) {
        u->page=0;rd_home_refresh(u);
    } else if(id==H_PASTE) paste(u);
    else if(id==H_PASSWORD)connect_to(u,0,"");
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
    } else if(id>=H_MORE && id<H_MORE+u->visible_count){
        if(!u->busy){u->busy=1;entry_menu(u,u->visible[id-H_MORE],id);u->busy=0;}
    }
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
