#include "rd_audit.h"
#include "rd_agent.h"
#include "rd_background.h"
#include "rd_health.h"
#include "rd_design.h"
#include "rd_identity.h"
#include "rd_local.h"
#include <process.h>
#include <time.h>
#include <wchar.h>

#define RECORDS L"events.dat"
int rd_audit_read(rd_activity *events){
    int rc=rd_secret_load(RECORDS,events,sizeof(*events));
    if(rc==1){*events=(rd_activity){.version=1};return 0;}
    return !rc&&rd_activity_valid(events)?0:-1;
}
static int logging(void){
    wchar_t file[MAX_PATH];
    return !rd_profile_path(file,L"settings.ini")&&GetPrivateProfileIntW(L"security",L"events",1,file);
}
static int store(enum rd_event kind,unsigned rights,unsigned tool,const char *tag){
    HANDLE mutex=CreateMutexW(NULL,FALSE,L"Local\\KodKalcor.RemoteDesktop.Events");
    if(!mutex)return -1;
    DWORD locked=WaitForSingleObject(mutex,400);
    if(locked!=WAIT_OBJECT_0&&locked!=WAIT_ABANDONED){CloseHandle(mutex);return -1;}
    rd_activity events={0};
    int rc=0;
    if(!kind)rc=rd_local_delete(RECORDS);
    else if(logging()){
        rc=rd_audit_read(&events);
        if(!rc){
            rd_activity_push(&events,kind,rights,tool,tag);
            rc=rd_secret_save(RECORDS,&events,sizeof(events));
        }
    }
    SecureZeroMemory(&events,sizeof(events));
    ReleaseMutex(mutex);CloseHandle(mutex);return rc;
}
void rd_audit(enum rd_event kind,unsigned rights,unsigned tool,const char *tag){
    if(kind==RD_EVENT_ACCEPT)rd_background_notice(rights&RD_ACCESS_FILES_ONLY?
        L"Начался сеанс передачи файлов.":rights&RD_ACCESS_CONTROL?
        L"Начался сеанс с управлением этим компьютером.":L"Начался показ экрана этого компьютера.");
    if(kind==RD_EVENT_THROTTLE)rd_background_notice(L"Несколько ошибок входа подряд. Приём временно приостановлен.");
    if(kind==RD_EVENT_AGENT_ALLOW)rd_background_notice(L"Владелец разрешил запросы ИИ. Ctrl + Alt + F11 отключает доступ.");
    store(kind,rights,tool,tag);
}
static void refresh_log(HWND w){
    HWND list=GetDlgItem(w,2223);
    rd_activity data={0};
    SendMessageW(list,LB_RESETCONTENT,0,0);
    if(rd_audit_read(&data)){
        SetDlgItemTextW(w,2224,L"Не удалось прочитать локальный журнал.");return;
    }
    for(unsigned i=0;i<data.count;i++){
        const rd_activity_entry *e=data.events+i;
        wchar_t label[80]={0},date[32]={0},line[260];
        MultiByteToWideChar(CP_UTF8,0,rd_event_label(e->kind),-1,label,80);
        time_t instant=(time_t)(e->when/1000);struct tm t;
        if(!localtime_s(&t,&instant))wcsftime(date,32,L"%d.%m.%Y %H:%M:%S",&t);
        const wchar_t *access=(e->rights&RD_ACCESS_FILES_ONLY)?L"Файлы":(e->rights&RD_ACCESS_CONTROL)?L"Управление":
                (e->rights&RD_ACCESS_VIEW)?L"Просмотр":L"";
        const char *tool=e->tool>0&&e->tool<=RD_TOOL_COUNT?rd_tool_name(e->tool-1):"";
        swprintf(line,260,L" %ls    %ls    %hs    %ls    %hs",date,label,e->tag,access,tool);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)line);
    }
    EnableWindow(GetDlgItem(w,2226),data.count!=0);
    SetDlgItemTextW(w,2224,data.count?L"Храним до 128 событий в профиле Windows. Содержимое действий и пароли не записываются.":
                         L"Событий пока нет. Журнал хранится только на этом компьютере.");
    SecureZeroMemory(&data,sizeof(data));
}
static struct {
    HANDLE thread;
    rd_health result;
    int measured;
} monitor;
static unsigned __stdcall check_nodes(void *unused){
    (void)unused;
    rd_network net={0};
    rd_health sample={0};
    if(!rd_network_load(&net)){
        strcpy(sample.host[0],net.relay);sample.port[0]=net.port;
        strcpy(sample.host[1],net.second);sample.port[1]=net.second_port;
    }
    rd_health_measure(&sample);
    SecureZeroMemory(sample.host,sizeof(sample.host));
    monitor.result=sample;
    return 0;
}
static void nodes(HWND w){
    if(monitor.thread&&WaitForSingleObject(monitor.thread,0)==WAIT_OBJECT_0){
        CloseHandle(monitor.thread);monitor.thread=NULL;
        monitor.measured=1;
    }
    EnableWindow(GetDlgItem(w,2220),!monitor.thread);
    for(int i=0;i<2;i++){
        int ms=!monitor.thread&&monitor.measured?monitor.result.ms[i]:-2;
        wchar_t text[64];
        if(monitor.thread)swprintf(text,64,L"Узел %d    Измерение…",i+1);
        else if(!monitor.measured)swprintf(text,64,L"Узел %d    Нет данных",i+1);
        else if(ms>=0)swprintf(text,64,L"Узел %d    %d мс",i+1,ms);
        else swprintf(text,64,L"Узел %d    %ls",i+1,ms==-1?L"Нет ответа":L"Не задан");
        SetDlgItemTextW(w,2221+i,text);
    }
}
static INT_PTR CALLBACK procedure(HWND w,UINT m,WPARAM a,LPARAM b){
    INT_PTR color=rd_colors(m,a,b,PAPER);if(color)return color;
    if(m==WM_INITDIALOG){
        rd_brand_window(w);
        rd_textfont(GetDlgItem(w,2221),18,600);rd_textfont(GetDlgItem(w,2222),18,600);
        rd_textfont(GetDlgItem(w,2223),14,400);
        rd_style(GetDlgItem(w,2220),RD_PRIMARY,0xe895,PAPER);
        rd_style(GetDlgItem(w,2225),RD_PLAIN,0,PAPER);
        rd_style(GetDlgItem(w,2226),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(w,2227),RD_QUIET,0xe72c,PAPER);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        CheckDlgButton(w,2225,logging()?BST_CHECKED:BST_UNCHECKED);
        nodes(w);refresh_log(w);SetTimer(w,1,350,NULL);return TRUE;
    }
    if(m==WM_TIMER&&monitor.thread){nodes(w);return TRUE;}
    if(m!=WM_COMMAND)return FALSE;
    switch(LOWORD(a)){
    case 2220:
        if(!monitor.thread)monitor.thread=(HANDLE)_beginthreadex(NULL,0,check_nodes,NULL,0,NULL);
        nodes(w);return TRUE;
    case 2225:{
        wchar_t path[MAX_PATH];
        int enabled=IsDlgButtonChecked(w,2225)==BST_CHECKED;
        if(rd_profile_path(path,L"settings.ini")||
           !WritePrivateProfileStringW(L"security",L"events",enabled?L"1":L"0",path))
            CheckDlgButton(w,2225,logging()?BST_CHECKED:BST_UNCHECKED);
        return TRUE;
    }
    case 2226:
        if(MessageBoxW(w,L"Очистить локальный журнал безопасности?",L"События",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES){
            if(store(0,0,0,NULL))MessageBoxW(w,L"Не удалось очистить журнал.",L"События",MB_ICONWARNING);
            refresh_log(w);
        }
        return TRUE;
    case 2227:refresh_log(w);return TRUE;
    case IDOK:case IDCANCEL:KillTimer(w,1);EndDialog(w,IDOK);return TRUE;
    }
    return FALSE;
}
void rd_audit_dialog(HWND owner){
    DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(115),owner,procedure,0);
}
