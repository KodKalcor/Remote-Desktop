#include "rd_window.h"
#include "rd_book.h"
#include "rd_local.h"
#include <process.h>
#include <stdio.h>
#include <time.h>

int rd_win_dav(void *,const rd_dav *,const char *,const char *,size_t,char *,size_t *,char [192]);

#define PROFILE L"webdav.dat"
static struct {
    int initialized,saved,locked,remember;
    HANDLE thread;
    ULONGLONG next;
    rd_dav account,request;
    rd_catalog data;
    int result;
    wchar_t status[256];
} sync_state;
#define profile sync_state
static void status(int result){
    MultiByteToWideChar(CP_UTF8,0,rd_sync_status(result),-1,profile.status,ARRAYSIZE(profile.status));
}
static void open_profile(void){
    if(profile.initialized)return;
    profile.initialized=1;
    profile.next=GetTickCount64()+14000;
    int rc=rd_secret_load(PROFILE,&profile.account,sizeof(profile.account));
    if(rc==1){
        wcscpy(profile.status,L"Без профиля книга и история сохраняются на этом ПК.");
    }else if(rc||!rd_dav_valid(&profile.account)){
        SecureZeroMemory(&profile.account,sizeof(profile.account));
        profile.locked=1;
        wcscpy(profile.status,L"Не удалось открыть сохранённый профиль. Отключите его и войдите заново.");
    }else{
        profile.saved=1;
        wcscpy(profile.status,L"Профиль сохранён для текущего пользователя Windows.");
    }
}
static unsigned __stdcall worker(void *arg){
    (void)arg;
    profile.result=rd_sync_run(&profile.request,&profile.data,rd_win_dav,NULL);
    return 0;
}
static void start(const rd_dav *settings,int remember){
    if(profile.thread)return;
    profile.next=GetTickCount64()+900000;
    if(!rd_dav_valid(settings)){status(RD_SYNC_CONFIG);return;}
    if(rd_book_read(&profile.data)){status(RD_SYNC_LOCAL);return;}
    profile.request=*settings;profile.remember=remember;
    profile.thread=(HANDLE)_beginthreadex(NULL,0,worker,NULL,0,NULL);
    if(!profile.thread){
        SecureZeroMemory(&profile.request,sizeof(profile.request));
        status(RD_SYNC_LOCAL);return;
    }
    wcscpy(profile.status,L"Синхронизация с WebDAV…");
}
int rd_account_tick(rd_ui *ui,int idle){
    open_profile();
    if(profile.thread){
        if(WaitForSingleObject(profile.thread,0)!=WAIT_OBJECT_0)return 1;
        CloseHandle(profile.thread);profile.thread=NULL;
        int result=profile.result;
        if(!result&&rd_book_commit(ui,&profile.data,0,NULL))result=RD_SYNC_LOCAL;
        status(result);
        if(!result){
            SYSTEMTIME t;GetLocalTime(&t);
            swprintf(profile.status,ARRAYSIZE(profile.status),L"Синхронизировано в %02u:%02u. Сеансов в истории: %u.",
                     t.wHour,t.wMinute,profile.data.used);
            if(!*profile.account.user){
                profile.account=profile.request;
                if(profile.remember){
                    if(rd_secret_save(PROFILE,&profile.account,sizeof(profile.account)))
                        wcscpy(profile.status,L"Синхронизация завершена. Профиль доступен только до выхода.");
                    else profile.saved=1;
                }
            }
        }
        SecureZeroMemory(&profile.request,sizeof(profile.request));
        SecureZeroMemory(&profile.data,sizeof(profile.data));
    }
    if(idle&&profile.account.automatic&&GetTickCount64()>=profile.next)start(&profile.account,profile.saved);
    return profile.thread!=NULL;
}
void rd_account_close(void){
    if(profile.thread){
        WaitForSingleObject(profile.thread,INFINITE);
        CloseHandle(profile.thread);
    }
    SecureZeroMemory(&profile,sizeof(profile));
}
static int read_field(HWND w,int id,char *buf,int cap){
    wchar_t text[1025];
    int ok=GetDlgItemTextW(w,id,text,ARRAYSIZE(text))&&
        WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,buf,cap,NULL,NULL);
    SecureZeroMemory(text,sizeof(text));return ok;
}
static void show_text(HWND w,int id,const char *s){
    wchar_t value[1025]={0};
    MultiByteToWideChar(CP_UTF8,0,s,-1,value,ARRAYSIZE(value));SetDlgItemTextW(w,id,value);
}
static void controls(HWND w){
    int linked=*profile.account.user!=0,busy=profile.thread!=NULL;
    int edit=!linked&&!busy&&!profile.locked;
    if(linked||profile.locked){
        show_text(w,2101,profile.account.folder);show_text(w,2102,profile.account.user);
        SetDlgItemTextW(w,2103,L"");
        CheckDlgButton(w,2104,profile.saved?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(w,2105,profile.account.automatic?BST_CHECKED:BST_UNCHECKED);
    }
    SendDlgItemMessageW(w,2103,EM_SETCUEBANNER,TRUE,(LPARAM)(linked?L"Подключено":L"Пароль приложения"));
    for(int id=2101;id<=2104;id++)EnableWindow(GetDlgItem(w,id),edit);
    EnableWindow(GetDlgItem(w,2105),!busy&&!profile.locked);
    EnableWindow(GetDlgItem(w,2106),!busy&&!profile.locked);
    EnableWindow(GetDlgItem(w,2107),!busy&&(linked||profile.locked));
    EnableWindow(GetDlgItem(w,2113),!busy&&SendDlgItemMessageW(w,2111,LB_GETCOUNT,0,0)>0);
    SetDlgItemTextW(w,2106,busy?L"Обмен…":linked?L"Синхронизировать":L"Подключить");
    SetDlgItemTextW(w,2114,profile.status);
}
static void history(HWND w){
    HWND list=GetDlgItem(w,2111);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    rd_catalog *book=malloc(sizeof(*book));
    if(book&&!rd_book_read(book)){
        for(unsigned i=0;i<book->used;i++){
            const rd_visit *v=book->history+i;
            wchar_t line[152],date[40]=L"";
            time_t stamp=(time_t)(v->when/1000);
            struct tm local;
            if(!localtime_s(&local,&stamp))wcsftime(date,40,L"%d.%m.%y %H:%M",&local);
            const wchar_t *mode=v->access&RD_ACCESS_FILES_ONLY?L"Файлы":v->access&RD_ACCESS_CONTROL?L"Управление":L"Просмотр";
            swprintf(line,152,L" %ls   ·   %hs   ·   %u:%02u:%02u   ·   %ls",date,v->id,
                     v->seconds/3600,v->seconds/60%60,v->seconds%60,mode);
            LRESULT row=SendMessageW(list,LB_ADDSTRING,0,(LPARAM)line);
            if(row>=0)SendMessageW(list,LB_SETITEMDATA,row,strtoul(v->id,NULL,10));
        }
    }
    free(book);
    int available=SendMessageW(list,LB_GETCOUNT,0,0)>0;
    EnableWindow(GetDlgItem(w,2112),available);
    if(available)SendMessageW(list,LB_SETCURSEL,0,0);
}
static void submit(HWND w){
    if(*profile.account.user){start(&profile.account,profile.saved);return;}
    rd_dav a={0};
    a.automatic=IsDlgButtonChecked(w,2105)==BST_CHECKED;
    int remember=IsDlgButtonChecked(w,2104)==BST_CHECKED;
    if(!read_field(w,2101,a.folder,sizeof(a.folder))||!read_field(w,2102,a.user,sizeof(a.user))||
       !read_field(w,2103,a.secret,sizeof(a.secret))||!rd_dav_valid(&a))status(RD_SYNC_CONFIG);
    else start(&a,remember);
    SetDlgItemTextW(w,2103,L"");
    SendDlgItemMessageW(w,2103,EM_EMPTYUNDOBUFFER,0,0);
    SecureZeroMemory(&a,sizeof(a));
}

static INT_PTR CALLBACK account_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    INT_PTR color=rd_colors(msg,wp,lp,PAPER);
    if(color)return color;
    rd_ui *ui=(rd_ui *)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(msg==WM_INITDIALOG){
        SetWindowLongPtrW(w,GWLP_USERDATA,lp);
        rd_brand_window(w);open_profile();
        rd_textfont(GetDlgItem(w,2100),19,600);rd_textfont(GetDlgItem(w,2110),19,600);
        rd_textfont(GetDlgItem(w,2111),13,400);
        rd_style(GetDlgItem(w,2106),RD_PRIMARY,0xe895,PAPER);
        rd_style(GetDlgItem(w,2107),RD_QUIET,0,PAPER);
        rd_style(GetDlgItem(w,2112),RD_SECONDARY,0xe8c8,PAPER);
        rd_style(GetDlgItem(w,2113),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        for(int i=2104;i<=2105;i++)rd_style(GetDlgItem(w,i),RD_PLAIN,0,PAPER);
        SendDlgItemMessageW(w,2101,EM_SETLIMITTEXT,1023,0);
        SendDlgItemMessageW(w,2101,EM_SETCUEBANNER,TRUE,(LPARAM)L"https://cloud.example.org/…");
        SendDlgItemMessageW(w,2102,EM_SETLIMITTEXT,191,0);
        SendDlgItemMessageW(w,2103,EM_SETLIMITTEXT,255,0);
        history(w);controls(w);SetTimer(w,1,300,NULL);return TRUE;
    }
    if(msg==WM_TIMER&&profile.thread&&!rd_account_tick(ui,0)){
        history(w);controls(w);return TRUE;
    }
    if(msg!=WM_COMMAND)return FALSE;
    int id=LOWORD(wp);
    if(id==IDCANCEL||id==IDOK){
        KillTimer(w,1);SetDlgItemTextW(w,2103,L"");EndDialog(w,id);return TRUE;
    }
    if(id==2112||(id==2111&&HIWORD(wp)==LBN_DBLCLK)){
        LRESULT row=SendDlgItemMessageW(w,2111,LB_GETCURSEL,0,0);
        if(row>=0){
            DWORD value=(DWORD)SendDlgItemMessageW(w,2111,LB_GETITEMDATA,row,0);
            wchar_t label[16];swprintf(label,16,L"%09lu",value);
            SetDlgItemTextW(w,2114,rd_clip_set(w,label)?L"Не удалось скопировать ID.":L"ID скопирован");
        }
        return TRUE;
    }
    if(profile.thread||HIWORD(wp)!=BN_CLICKED)return FALSE;
    if(id==2106&&!profile.locked)submit(w);
    else if(id==2107){
        if(MessageBoxW(w,L"Отключить WebDAV на этом ПК? Книга, история и файл на сервере сохранятся.",
                         L"Профиль",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return TRUE;
        if(rd_local_delete(PROFILE))status(RD_SYNC_LOCAL);
        else{
            SecureZeroMemory(&profile,sizeof(profile));open_profile();
            for(int i=2101;i<=2103;i++)SetDlgItemTextW(w,i,L"");
            CheckDlgButton(w,2104,BST_UNCHECKED);CheckDlgButton(w,2105,BST_UNCHECKED);
        }
    }else if(id==2105&&*profile.account.user){
        int former=profile.account.automatic;
        profile.account.automatic=IsDlgButtonChecked(w,id)==BST_CHECKED;
        if(profile.saved&&rd_secret_save(PROFILE,&profile.account,sizeof(profile.account))){
            profile.account.automatic=former;status(RD_SYNC_LOCAL);
        }else{
            profile.next=GetTickCount64()+1000;
            wcscpy(profile.status,profile.account.automatic?L"Синхронизация включена.":L"Синхронизация только вручную.");
        }
    }else if(id==2113){
        if(MessageBoxW(w,L"Очистить историю? После синхронизации она исчезнет и на других устройствах. Адресная книга сохранится.",
                         L"История сеансов",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return TRUE;
        if(rd_book_commit(ui,NULL,1,NULL))status(RD_SYNC_LOCAL);
        else wcscpy(profile.status,L"История очищена.");
        history(w);
    }else return FALSE;
    controls(w);return TRUE;
}
void rd_account_show(HWND owner,rd_ui *ui){
    if(ui&&!rd_tabs_parent())DialogBoxParamW(ui->hinstance,MAKEINTRESOURCEW(113),owner,account_proc,(LPARAM)ui);
}
