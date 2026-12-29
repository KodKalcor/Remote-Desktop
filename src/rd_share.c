#include "rd_session.h"
#include "rd_size.h"
#include "rd_local.h"
#include "rd_devices.h"
#include "rd_audit.h"
#include "rd_scope.h"
#include "rd_agent.h"
#include "rd_audio.h"
#include "rd_design.h"
#include "rd_pacing.h"
#include "rd_video.h"
#include "rd_direct.h"
#include <bcrypt.h>
#include "rd_identity.h"
#include "rd_otp.h"
#include "rd_access.h"
#include "rd_background.h"
#include "rd_pair.h"
#include "rd_record.h"
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CONSENT_TIMEOUT 60000

static HWND panel;
static int local_only,record_in,show_cursor=1;
static rd_record *incoming_video;
void rd_share_preferences(int record,int cursor) {
    record_in=record;show_cursor=cursor;
    if(!record)rd_record_finish(&incoming_video);
}
static int closing;

static int suspended,outgoing,accepting,ticking,discard_worker;
static uint16_t listen_port;
static char device_id[10];
static HANDLE worker,instance;
static SOCKET discovery=INVALID_SOCKET;
static ULONGLONG issued,retry_after,failed_since,cooldown_until;
static unsigned failed_handshakes;
static struct {
    rd_network net;
    int network_error;
    rd_policy policy;
    char password[20],room[9];
    unsigned char key[16];
    rd_transport *server;
} registration;
static int prepare_view(void);
static void retire(int renew);

static rd_monitor_info monitors[16];
static int monitor_count;

typedef struct sharing {
    rd_transport *server;
    rd_connection *peer;
    rd_input_injector *input;
    rd_screen_capture *capture;
    rd_monitor_info monitor;
    unsigned char access;
    int login,owner_confirmed,redial,lock_on_end;
    int proof_pending,identified,announced,agent_hotkey;
    rd_device viewer;
    uint16_t pointer[3];
    ULONGLONG activity;
    wchar_t comparison[64];
    unsigned char held[256], buttons[3];
    ULONGLONG last_seen, last_frame, last_display_check;
    uint32_t seq, acked, switch_seq, in_flight[3];
    rd_pacing pace;
    int changing;
    int quality, fps, stopped, files_only, otp_pending;
    int width, height;
    rd_call approved;
    rd_scope scope;
    rd_inspection *inspection;
    int agent_switch;
    uint32_t ticket;
    ULONGLONG approved_until;
    HWND approved_target;
    uint8_t *pixels, *scaled, *previous;
    size_t pixel_cap, scaled_cap, prev_cap, prev_len;
    rd_image jpeg;
    rd_video *encoder;
    unsigned allowed_formats;
    rd_direct *direct;
    int direct_requested,direct_allowed;
    rd_transfer file;
    rd_sound *audio;
} sharing;
static sharing session;
static void record_event(enum rd_event e,unsigned tool){
    char tag[13]={0};
    if(session.identified){
        wchar_t key[48];
        rd_key_label(session.viewer.key,key);
        int n=0;
        for(int i=0;key[i]&&n<12;i++)if(key[i]!=' ')tag[n++]=(char)key[i];
    }
    rd_audit(e,session.access,tool,tag);
}
static void failed_login(enum rd_event kind){
    ULONGLONG now=GetTickCount64();
    if(!failed_handshakes||now-failed_since>=60000){
        failed_since=now;failed_handshakes=0;
    }
    record_event(kind,0);
    if(++failed_handshakes>=5){
        failed_handshakes=0;cooldown_until=now+10000;
        record_event(RD_EVENT_THROTTLE,0);
    }
}


static int embedded;
static int file_tab;
static ULONGLONG session_since;
static void show_control(int id,int visible) {
    ShowWindow(GetDlgItem(panel,id),visible?SW_SHOWNA:SW_HIDE);
}
static void arrange_embedded(int w,int h) {
    int paired=session.peer&&session.peer->authenticated;
    int request=session.peer&&!paired;
    int incoming=!!session.peer;
    int x=w/2;
    int perms[]={1105,1106,1107,1117,1123};
    for(size_t i=0;i<ARRAYSIZE(perms);i++)show_control(perms[i],incoming&&!session.files_only);
    show_control(1110,request||!accepting);
    show_control(1111,accepting);
    show_control(1118,accepting&&!incoming);
    show_control(1119,!incoming);
    show_control(1120,!incoming&&session.server);
    show_control(1116,!incoming);
    show_control(1121,!incoming);
    show_control(1115,paired);
    show_control(1136,paired&&session.identified);
    show_control(1137,paired&&rd_agent_peer(session.peer)&&!session.files_only);
    rd_place(panel,1137,199,155,128,32);
    rd_place(panel,1136,109,45,222,28);
    show_control(1114,paired);
    show_control(1122,paired);
    show_control(1112,paired&&file_tab&&!session.files_only);
    show_control(1113,paired&&file_tab);
    show_control(1135,paired&&file_tab);
    show_control(1124,paired&&file_tab);
    show_control(1125,paired&&file_tab&&!session.files_only);
    if(!incoming) {
        rd_place(panel,1119,x-328,10,160,40);
        rd_place(panel,1118,x+168,12,175,38);
        rd_place(panel,1120,x+115,57,120,29);
        rd_place(panel,1116,24,102,168,34);
        rd_place(panel,1121,202,102,131,34);
        rd_place(panel,1111,w-139,102,115,34);
        rd_place(panel,1110,w-222,102,198,34);
        rd_place(panel,1108,25,147,w-50,31);
        return;
    }
    int split=350;
    rd_place(panel,1123,23,193,304,162);
    rd_place(panel,1105,23,231,141,29);
    rd_place(panel,1106,170,231,157,29);
    rd_place(panel,1117,23,264,141,29);
    rd_place(panel,1107,170,264,157,29);
    rd_place(panel,1108,23,311,302,78);
    rd_place(panel,1110,23,h-88,145,42);
    rd_place(panel,1111,request?177:23,h-88,request?150:304,42);
    rd_place(panel,1115,23,h-38,306,25);
    int width=w-split;
    int half=width/2;
    rd_place(panel,1114,split,0,half,44);
    rd_place(panel,1122,split+half,0,width-half,44);
    rd_style(GetDlgItem(panel,1114),!file_tab?RD_SELECTED:RD_TAB,0xe8bd,PAPER);
    rd_style(GetDlgItem(panel,1122),file_tab?RD_SELECTED:RD_TAB,0xe8a5,PAPER);
    int gap=6,columns=session.files_only?2:4,size=(width-32-(columns-1)*gap)/columns;
    rd_place(panel,1113,split+16,83,size,38);
    rd_place(panel,1135,split+16+size+gap,83,size,38);
    rd_place(panel,1112,split+16+2*(size+gap),83,size,38);
    rd_place(panel,1125,split+16+3*(size+gap),83,size,38);
    rd_place(panel,1124,split+24,150,width-50,h-180);
    if(paired) {
        HWND chat=rd_chat_dock(panel,session.peer);
        if(chat) {
            rd_place(panel,1126,split+1,46,width-2,h-48);
            show_control(1126,!file_tab);
        }
    }
}
static HWND root(void) { return GetAncestor(panel,GA_ROOT); }
static void arrange(void) {
    RECT rc;
    GetClientRect(panel,&rc);
    int w=rd_units(panel,rc.right),h=rd_units(panel,rc.bottom);
    if(embedded) {
        arrange_embedded(w,h);
        InvalidateRect(panel,NULL,FALSE);
        return;
    }
    show_control(1121,!session.peer);
    show_control(1136,0);
    show_control(1137,session.peer&&session.peer->authenticated&&rd_agent_peer(session.peer)&&!session.files_only);
    for(int id=1122;id<=1125;id++)show_control(id,0);
    int left=22, span=w-44,half=(span-8)/2;
    int active=session.server!=NULL,paired=session.peer&&session.peer->authenticated;
    int request=session.peer&&!paired;
    int compact=h<536;
    int offset=compact?-15:0;
    rd_place(panel,1119,w-158,51+offset,136,29);
    rd_place(panel,1120,w-126,125+offset,104,29);
    ShowWindow(GetDlgItem(panel,1120),active&&!session.peer?SW_SHOWNA:SW_HIDE);
    rd_place(panel,1110,left,212+offset,request?half:span,38);
    rd_place(panel,1118,left,212+offset,span-79,38);
    rd_place(panel,1111,request?left+half+8:w-93,212+offset,request?span-half-8:71,38);
    if(paired)rd_place(panel,1111,left,212+offset,span,38);
    ShowWindow(GetDlgItem(panel,1110),!accepting||request?SW_SHOWNA:SW_HIDE);
    ShowWindow(GetDlgItem(panel,1118),accepting&&!session.peer?SW_SHOWNA:SW_HIDE);
    ShowWindow(GetDlgItem(panel,1111),accepting?SW_SHOWNA:SW_HIDE);
    rd_place(panel,1116,left,320+offset,span-116,31);
    rd_place(panel,1121,left+span-112,320+offset,112,31);
    rd_place(panel,1137,left+span-112,320+offset,112,31);
    rd_place(panel,1105,left,392+offset,half,27);
    rd_place(panel,1106,left+half+6,392+offset,half+2,27);
    rd_place(panel,1117,left,422+offset,half,27);
    rd_place(panel,1107,left+half+6,422+offset,half+2,27);
    rd_place(panel,1108,left,457+offset,span,48);
    for(int id=1112;id<=1114;id++) {
        ShowWindow(GetDlgItem(panel,id),paired?SW_SHOW:SW_HIDE);
        rd_place(panel,id,left+(id-1112)*((span+6)/3),509+offset,(span+6)/3-6,32);
    }
    ShowWindow(GetDlgItem(panel,1115),active&&h>=(paired?578:535)?SW_SHOW:SW_HIDE);
    rd_place(panel,1115,left,h-30,span,25);
    InvalidateRect(panel,NULL,FALSE);
}
static void paint_share(void) {
    rd_paint p;
    rd_begin(&p,panel);
    int w=p.w,span=w-44,y=p.h<536?-15:0;
    if(embedded) {
        wchar_t label[16];
        rd_id_label(label,device_id);
        rd_box(&p,0,0,w+1,p.h+1,0,PAPER,PAPER);
        if(!session.peer) {
            rd_label(&p,w/2-163,0,326,58,label,43,500,rd_dark?DANGER:RGB(225,53,64),DT_CENTER);
            wchar_t password[48]={0};
            GetDlgItemTextW(panel,1104,password,48);
            rd_label(&p,w/2-226,58,114,27,L"Пароль",14,500,MUTED,DT_RIGHT);
            rd_label(&p,w/2-104,58,217,27,*password?password:accepting?L"Подключение…":L"Приём отключён",16,600,INK,DT_CENTER);
            SecureZeroMemory(password,sizeof(password));
            rd_box(&p,24,94,w-48,1,0,LINE,LINE);
        } else {
            int paired=session.peer->authenticated;
            rd_box(&p,349,0,1,p.h,0,LINE,LINE);
            rd_box(&p,23,24,75,75,9,BLUE,BLUE);
            rd_glyph(&p,43,44,35,0xe77b,RGB(255,255,255));
            rd_label(&p,112,21,222,24,incoming_video?L"Идёт запись":paired?L"Подключено":L"Запрос доступа",17,600,paired?GREEN:INK,0);
            wchar_t title[72];
            if(*session.viewer.name)swprintf(title,72,L"✓  %.24ls",session.viewer.name);
            else swprintf(title,72,L"Ваш ID   %ls",label);
            if(!paired||!session.identified)rd_label(&p,112,47,222,24,title,14,400,*session.viewer.name?GREEN:MUTED,0);
            unsigned elapsed=(unsigned)((GetTickCount64()-session_since)/1000);
            swprintf(title,72,L"%02u:%02u:%02u",elapsed/3600,elapsed/60%60,elapsed%60);
            rd_label(&p,112,74,222,22,title,14,500,INK,0);
            if(!session.files_only) {
                wchar_t current[90];
                if(paired)swprintf(current,90,L"Экран %d из %d  ·  %d × %d",session.monitor.index+1,
                      monitor_count,session.monitor.width,session.monitor.height);
                else swprintf(current,90,L"Доступных экранов  ·  %d",monitor_count);
                rd_label(&p,23,105,310,23,current,14,600,INK,0);
                rd_label(&p,23,130,315,23,L"Участник может переключать экраны",14,400,MUTED,0);
                rd_label(&p,23,165,260,23,L"Профиль доступа",14,600,INK,0);
            }
            if(session.files_only) {
                rd_box(&p,23,137,302,1,0,LINE,LINE);
                rd_glyph(&p,24,164,22,0xe8a5,BRAND);
                rd_label(&p,58,158,265,30,L"Файлы и чат",17,600,INK,0);
                rd_label(&p,23,203,308,24,L"Экран и управление отключены.",14,400,MUTED,0);
                rd_label(&p,23,231,308,24,L"Приём каждого файла можно отклонить.",14,400,MUTED,0);
            }
            if(!paired) {
                rd_glyph(&p,350+(w-350)/2-25,p.h/2-85,50,0xe72e,BRAND);
                rd_label(&p,350,p.h/2-16,w-350,31,L"Входящее подключение",22,600,INK,DT_CENTER);
                rd_label(&p,350,p.h/2+20,w-350,31,*session.comparison?session.comparison:L"Вход по паролю",19,600,BRAND,DT_CENTER);
                rd_label(&p,350,p.h/2+57,w-350,31,L"Отклоните запрос, если вы его не ждали.",15,400,MUTED,DT_CENTER);
            }
        }
        rd_end(&p);
        return;
    }
    rd_box(&p,0,0,w+2,p.h+2,0,SIDE,SIDE);
    rd_box(&p,w-1,0,1,p.h,0,LINE,LINE);
    rd_label(&p,22,17+y/2,span-28,32,L"Ваш компьютер",21,600,INK,0);
    rd_glyph(&p,w-44,24+y/2,19,0xe7f4,BRAND);
    rd_label(&p,22,55+y,span-140,23,L"Ваш ID",14,600,MUTED,0);
    wchar_t label[16];
    rd_id_label(label,device_id);
    rd_label(&p,22,80+y,span,39,label,28,600,BRAND,0);
    rd_label(&p,22,128+y,span-103,22,session.peer?L"Состояние сеанса":L"Временный пароль",14,600,MUTED,0);
    if(session.peer) {
        int ok=session.peer->authenticated;
        rd_box(&p,22,156+y,span,42,7,SOFT,SOFT);
        rd_glyph(&p,34,168+y,18,ok?0xe73e:0xe823,ok?GREEN:BRAND);
        rd_label(&p,63,156+y,span-48,42,!ok&&*session.comparison?session.comparison:session.files_only?L"Передача файлов":
                 ok?L"Идёт показ экрана":L"Входящий запрос",16,600,INK,0);
    } else if (session.server) {
        wchar_t password[24];
        GetDlgItemTextW(panel,1104,password,24);
        rd_label(&p,22,157+y,span,35,password,19,600,INK,0);
        SecureZeroMemory(password,sizeof(password));
    } else {
        rd_label(&p,22,157+y,span,35,!accepting?L"Приём отключён":
            (retry_after>GetTickCount64()?L"Нет соединения":L"Подключение…"),17,500,MUTED,0);
    }
    if(!session.files_only) {
        rd_label(&p,22,261+y,span,21,L"Участник может переключать экраны",14,600,MUTED,0);
        if(session.peer && session.peer->authenticated) {
            swprintf(label,16,L"Экран %d из %d",session.monitor.index+1,monitor_count);
            rd_label(&p,22,286+y,span,21,label,14,500,INK,0);
        }
    }
    rd_box(&p,22,354+y,span,1,0,LINE,LINE);
    rd_label(&p,22,362+y,span,25,L"Разрешения",16,600,INK,0);
    rd_end(&p);
}
enum { PROFILE_VIEW, PROFILE_CONTROL, PROFILE_EXCHANGE, PROFILE_FULL, PROFILE_CUSTOM };

static void select_profile(int profile) {
    int full=profile==PROFILE_FULL;
    CheckDlgButton(panel,1105,full||profile==PROFILE_CONTROL?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,1106,full||profile==PROFILE_EXCHANGE?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,1117,full?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,1107,BST_UNCHECKED);
    SendDlgItemMessageW(panel,1123,CB_SETCURSEL,profile,0);
}

static void style_share(void) {
    rd_style(GetDlgItem(panel,1121),RD_PLAIN,0xea18,PAPER);
    rd_style(GetDlgItem(panel,1125),RD_SECONDARY,0xe749,PAPER);
    const wchar_t *profiles[]={L"Только просмотр",L"Управление",L"Просмотр и обмен файлами",L"Полный доступ",L"Свои разрешения"};
    for(unsigned i=0;i<ARRAYSIZE(profiles);i++)SendDlgItemMessageW(panel,1123,CB_ADDSTRING,0,(LPARAM)profiles[i]);
    SendDlgItemMessageW(panel,1123,CB_SETCURSEL,0,0);
    if(embedded) {
        SetDlgItemTextW(panel,1118,L"Пригласить");
        SetDlgItemTextW(panel,1119,L"Ваш ID");
    }
    if (!embedded) {
        rd_brand_window(panel);
        RECT r={0,0,rd_px(panel,354),rd_px(panel,590)};
        AdjustWindowRectExForDpi(&r,(DWORD)GetWindowLongPtrW(panel,GWL_STYLE),FALSE,0,rd_dpi(panel));
        RECT work;
        SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        int width=r.right-r.left,height=min(work.bottom-work.top,r.bottom-r.top);
        SetWindowPos(panel,NULL,(work.right+work.left-width)/2,(work.bottom+work.top-height)/2,
                     width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    rd_style(GetDlgItem(panel,1119),RD_QUIET,0xe8c8,SIDE);
    rd_style(GetDlgItem(panel,1120),RD_QUIET,0xe72c,SIDE);
    rd_style(GetDlgItem(panel,1116),RD_PLAIN,0xe774,SIDE);
    rd_textfont(GetDlgItem(panel,1123),15,400);
    rd_textfont(GetDlgItem(panel,1124),15,400);
    rd_textfont(GetDlgItem(panel,1108),13,400);
    rd_textfont(GetDlgItem(panel,1115),13,400);
    rd_style(GetDlgItem(panel,1110),RD_PRIMARY,0xe710,SIDE);
    rd_style(GetDlgItem(panel,1118),RD_PRIMARY,0xe8c8,SIDE);
    rd_style(GetDlgItem(panel,1111),RD_DANGER,0,SIDE);
    rd_style(GetDlgItem(panel,1112),RD_SECONDARY,0xe77f,SIDE);
    rd_style(GetDlgItem(panel,1113),RD_SECONDARY,0xe8a5,SIDE);
    rd_style(GetDlgItem(panel,1137),RD_QUIET,0xe713,SIDE);
    rd_style(GetDlgItem(panel,1136),RD_QUIET,0xe72e,SIDE);
    rd_style(GetDlgItem(panel,1135),RD_SECONDARY,0xe8b7,SIDE);
    rd_style(GetDlgItem(panel,1114),RD_SECONDARY,0xe8bd,SIDE);
    int ids[]={1105,1106,1107,1117};
    for(size_t i=0;i<ARRAYSIZE(ids);i++) rd_style(GetDlgItem(panel,ids[i]),RD_PLAIN,0,SIDE);
}

static void status(const wchar_t *s) {
    SetDlgItemTextW(panel,1108,s);
    if(embedded && session.peer)SetDlgItemTextW(panel,1124,s);
}

static void enable(int id, int yes) {
    EnableWindow(GetDlgItem(panel,id),yes);
}

static void controls(void) {
    int active = session.server != NULL;
    if (embedded && !closing) SendMessageW(root(),RD_SHARING,session.peer!=NULL,0);
    arrange();
    int paired = session.peer && session.peer->authenticated;
    enable(1116,!session.peer);
    enable(1118,active && !session.peer);
    enable(1119,*device_id!=0);
    unsigned mask=session.peer?session.viewer.mask:RD_DEVICE_RIGHTS;
    if(session.peer&&!session.proof_pending){
        const unsigned permits[]={RD_ACCESS_CONTROL,RD_ACCESS_EXCHANGE,RD_ACCESS_AI,RD_ACCESS_SOUND};
        const int ids[]={1105,1106,1107,1117};
        for(int i=0;i<4;i++)if(!(mask&permits[i])&&IsDlgButtonChecked(panel,ids[i])){
            CheckDlgButton(panel,ids[i],BST_UNCHECKED);
            SendDlgItemMessageW(panel,1123,CB_SETCURSEL,PROFILE_CUSTOM,0);
        }
    }
    if(session.identified&&paired)
        SetDlgItemTextW(panel,1136,*session.viewer.name?session.viewer.name:L"Запомнить устройство");
    SetDlgItemTextW(panel,1137,session.scope.window?L"Одно окно":L"Окно ИИ");
    enable(1137,(mask&RD_ACCESS_AI)&&!session.files_only);
    enable(1107,!session.files_only&&(mask&RD_ACCESS_AI)&&IsDlgButtonChecked(panel,1105)==BST_CHECKED);
    enable(1105,!session.files_only&&(mask&RD_ACCESS_CONTROL));
    enable(1106,!session.files_only&&(mask&RD_ACCESS_EXCHANGE));
    enable(1117,!session.files_only&&(mask&RD_ACCESS_SOUND));
    /* A password peer first declares screen vs file-only. Never start a
       desktop from a click while the file-session request is in flight. */
    int declared=!session.peer||rd_login_method(session.peer)==RD_REQUEST||
                 !rd_login_supported(session.peer)||session.login||session.files_only;
    enable(1110,!session.stopped&&declared&&!session.proof_pending&&(session.otp_pending==0||session.otp_pending==2) &&
                ((!accepting&&*device_id) || (session.peer && !paired)));
    enable(1121,!session.peer && *device_id);
    enable(1125,paired && !session.files_only && (session.access & RD_ACCESS_EXCHANGE));
    enable(1111,accepting);
    enable(1112,paired && !session.files_only && (session.access & RD_ACCESS_EXCHANGE) &&
           rd_desktop_flag(L"clipboard",1));
    enable(1113,paired && (session.access & RD_ACCESS_EXCHANGE));
    enable(1135,paired && (session.access & RD_ACCESS_EXCHANGE));
    enable(1114,paired);
    SetDlgItemTextW(panel,1110,session.peer?L"Разрешить":L"Принимать запросы");
    rd_style(GetDlgItem(panel,1110),RD_PRIMARY,session.peer?0xe73e:0xe710,SIDE);
    SetDlgItemTextW(panel,1111,session.peer?(paired?L"Отключить":L"Отклонить"):L"Стоп");
}

static void release_input(void) {
    for (int i=0;i<256;++i) {
        if (session.held[i]) {
            rd_input_event e = {.type=RD_INPUT_KEY_UP};
            e.data.key.key = (rd_key_code)i;
            e.data.key.is_extended = session.held[i]-1;
            rd_input_inject(session.input,&e);
            session.held[i] = 0;
        }
    }
    for (int i=0;i<3;++i) {
        if (session.buttons[i]) rd_input_mouse_button(session.input,(rd_mouse_button)i,0);
        session.buttons[i] = 0;
    }
}

static void stop_session(const wchar_t *reason) {
    if (session.stopped) return;
    session.stopped = 1;
    if(session.peer&&rd_windows_peer(session.peer)&&!session.redial)
        rd_connection_send(session.peer,RD_MSG_DISCONNECT,NULL,0);
    release_input();
    if (session.server) rd_transport_stop(session.server);
    status(reason);
}

static int send_displays(void) {
    rd_displays list={.count=monitor_count,.active=session.monitor.index+1};
    for(int i=0;i<monitor_count;i++) {
        list.width[i]=monitors[i].width;list.height[i]=monitors[i].height;
    }
    uint8_t bytes[RD_DISPLAYS_WIRE_SIZE];
    int n=rd_displays_pack(bytes,&list);
    return n<0?-1:rd_connection_send(session.peer,RD_MSG_DISPLAYS,bytes,n);
}
static void grant_access(void) {
    if (!session.peer || session.stopped || session.otp_pending || session.proof_pending) return;
    int first=!session.peer->authenticated;
    if(!session.peer->authenticated && !session.files_only && prepare_view()) {
        stop_session(L"Не удалось открыть выбранный экран.");return;
    }
    unsigned char mode = RD_ACCESS_VIEW;
    if (IsDlgButtonChecked(panel,1105)==BST_CHECKED && session.input) {
        mode |= RD_ACCESS_CONTROL;
        if (IsDlgButtonChecked(panel,1107)==BST_CHECKED) mode |= RD_ACCESS_AI;
    }
    if (IsDlgButtonChecked(panel,1106)==BST_CHECKED) mode |= RD_ACCESS_EXCHANGE;
    if (IsDlgButtonChecked(panel,1117)==BST_CHECKED) mode |= RD_ACCESS_SOUND;
    if(session.scope.window&&(!rd_scope_valid(&session.scope)||!rd_agent_peer(session.peer))){
        mode&=(unsigned char)~RD_ACCESS_AI;
        CheckDlgButton(panel,1107,BST_UNCHECKED);
    }
    mode&=(unsigned char)session.viewer.mask;
    if(!(mode&RD_ACCESS_CONTROL))release_input();
    if(!(mode&RD_ACCESS_SOUND))rd_sound_close(&session.audio);
    if(session.files_only){
        if(!(session.viewer.mask&RD_ACCESS_EXCHANGE)){
            stop_session(L"Для этого устройства передача файлов запрещена.");return;
        }
        mode=RD_ACCESS_EXCHANGE|RD_ACCESS_FILES_ONLY;
    }
    unsigned prior=session.access;
    session.access = mode;
    if(first)record_event(RD_EVENT_ACCEPT,0);
    else if(prior!=mode)record_event(RD_EVENT_PERMISSION,0);
    if((prior^mode)&RD_ACCESS_AI){
        record_event(mode&RD_ACCESS_AI?RD_EVENT_AGENT_ALLOW:RD_EVENT_AGENT_OFF,0);
        if(mode&RD_ACCESS_AI){
            session.agent_hotkey=!!RegisterHotKey(panel,2,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F11);
            SetDlgItemTextW(panel,1115,session.agent_hotkey?L"Ctrl + Alt + F11     Отключить ИИ":L"Снимите галочку «ИИ-агенты» для остановки.");
        }else{
            if(session.agent_hotkey)UnregisterHotKey(panel,2);
            session.agent_hotkey=0;
            SetDlgItemTextW(panel,1115,L"Ctrl + Alt + F12     Завершить показ");
        }
    }
    if((mode&RD_ACCESS_CONTROL)&&registration.policy.lock_on_end)session.lock_on_end=1;
    if (!(mode & RD_ACCESS_EXCHANGE)) rd_file_close(&session.file);
    if (!(mode & RD_ACCESS_AI)) {
        rd_inspect_cancel(&session.inspection);
        session.approved_until=0;
        SecureZeroMemory(&session.approved,sizeof(session.approved));
    }
    if(first) {
        session.activity=GetTickCount64();
        failed_handshakes=0;
    }
    session.peer->authenticated = 1;
    session.last_seen = GetTickCount64();
    unsigned char limited=session.scope.window!=NULL;
    if (((mode&RD_ACCESS_AI)&&rd_agent_peer(session.peer)&&
         rd_connection_send(session.peer,RD_MSG_AGENT_SCOPE,&limited,1))||
        rd_connection_send(session.peer,RD_MSG_ACCESS,&mode,1) ||
        (first&&!session.files_only&&rd_connection_displays(session.peer)&&send_displays())) {
        stop_session(L"Соединение прервано.");
        return;
    }
    status(session.files_only?L"Доступны файлы и чат. Экран не передаётся." :
           (mode&RD_ACCESS_AI)&&limited?L"ИИ ограничен одним окном. Снимки экрана для ИИ недоступны.":
           mode & RD_ACCESS_AI ? L"ИИ-агенты могут получать снимки экрана. Каждое действие требует вашего подтверждения."
           : mode & RD_ACCESS_CONTROL ? L"Экран виден участнику. Доступны мышь и клавиатура."
                                    : L"Идёт показ экрана. Управление отключено.");
    controls();
}

static void password_access(void) {
    if(!session.peer||session.peer->authenticated||session.stopped||session.otp_pending||session.proof_pending)return;
    int method=rd_login_method(session.peer);
    if(method!=RD_TEMPORARY&&method!=RD_PERSONAL)return;
    DWORD policy=registration.policy.automatic;
    if(session.files_only) {
        if(policy!=RD_POLICY_FULL)return;
    } else if(!session.login||policy==RD_POLICY_CONFIRM)return;
    grant_access();
}
static void connected(rd_connection *c, void *ctx) {
    (void)ctx;
    session.peer = c;
    session.proof_pending=rd_device_peer(c);
    select_profile(registration.policy.automatic==RD_POLICY_FULL?PROFILE_FULL:
        registration.policy.automatic==RD_POLICY_CONTROL&&rd_login_method(c)!=RD_REQUEST?PROFILE_CONTROL:PROFILE_VIEW);
    if(!session.proof_pending&&rd_trust_lookup(&session.viewer)<0){
        record_event(RD_EVENT_DEVICE_BLOCK,0);
        stop_session(L"Устройство не входит в список разрешённых.");return;
    }
    if(!session.proof_pending){session.announced=1;record_event(RD_EVENT_REQUEST,0);}
    session.direct_allowed=rd_network_option(L"direct");
    if(rd_login_method(c)==RD_REQUEST) {
        char code[10];
        if(!registration.policy.requests||(registration.policy.requests==2&&
           (!IsWindowVisible(root())||IsIconic(root())))||rd_login_code(c,code)){
            stop_session(L"Подключение по запросу недоступно.");return;
        }
        swprintf(session.comparison,64,L"Сверьте код    %hs",code);
    }
    monitor_count=rd_screen_get_monitors(monitors,RD_DISPLAY_LIMIT);
    file_tab=0;
    session_since=GetTickCount64();
    WSAAsyncSelect(c->socket,panel,RD_SOCKET_EVENT,FD_READ|FD_WRITE|FD_CLOSE);
    session.last_seen = GetTickCount64();
    SetDlgItemTextW(panel,1104,L"");
    if(!*session.comparison)SecureZeroMemory(registration.password,sizeof(registration.password));
    SetDlgItemTextW(panel,1115,RegisterHotKey(panel,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F12)?
        L"Ctrl + Alt + F12     Завершить показ":L"Для отключения закройте это окно.");
    session.otp_pending=rd_otp_enabled();
    if(session.otp_pending==1&&*session.comparison)session.otp_pending=2;
    if(session.otp_pending<0 || (session.otp_pending==1 && rd_connection_send(c,RD_MSG_TOTP_REQUEST,NULL,0))) {
        stop_session(L"Не удалось проверить настройки защиты. Вход заблокирован.");
        return;
    }
    status(*session.comparison?L"Перед разрешением сравните код с собеседником.":session.otp_pending?L"Ожидание кода из приложения-аутентификатора.":
           registration.policy.automatic?L"Пароль принят. Проверяем параметры сеанса…":L"Разрешить показ с возможностью переключать мониторы?");
    controls();
    if (!IsWindowVisible(root())||IsIconic(root())) ShowWindow(root(),SW_RESTORE);
    SetForegroundWindow(root());
    SetFocus(GetDlgItem(panel,1111));
    FlashWindow(root(),TRUE);
}

static void disconnected(rd_connection *c, void *ctx) {
    (void)ctx;
    if (session.peer == c) {
        session.peer = NULL;
        stop_session(L"Участник отключился. Пароль будет обновлён.");
    } else if(!session.peer && !session.stopped)failed_login(RD_EVENT_BAD_LOGIN);
}

static int apply_input(rd_input_event *e) {
    if (!(session.access & RD_ACCESS_CONTROL) || !session.input || session.changing) return -1;
    HWND foreground = GetForegroundWindow();
    if (e->type <= RD_INPUT_MOUSE_WHEEL) {
        int x = session.monitor.x + MulDiv(e->data.mouse.x,session.monitor.width-1,65535);
        int y = session.monitor.y + MulDiv(e->data.mouse.y,session.monitor.height-1,65535);
        HWND hit = WindowFromPoint((POINT){x,y});
        if ((hit && GetAncestor(hit,GA_ROOTOWNER)==root()) || !SetCursorPos(x,y)) {
            release_input();
            return -1;
        }
        if (e->type==RD_INPUT_MOUSE_MOVE) return 0;
        if (e->type==RD_INPUT_MOUSE_DOWN || e->type==RD_INPUT_MOUSE_UP)
            session.buttons[e->data.mouse.button] = e->type==RD_INPUT_MOUSE_DOWN;
    } else {
        if (foreground && GetAncestor(foreground,GA_ROOTOWNER)==root()) {
            release_input();
            return -1;
        }
        session.held[e->data.key.key] = e->type==RD_INPUT_KEY_DOWN ? 1+e->data.key.is_extended : 0;
    }
    return rd_input_inject(session.input,e);
}

static int swap_monitor(int index);
static void frame_acked(uint32_t seq){
    if(seq-session.acked!=1||session.seq==session.acked)return;
    rd_direct_acked(session.direct,seq);
    rd_pacing_ack(&session.pace,seq,GetTickCount64());
    session.acked=seq;
    session.in_flight[seq%3]=0;
    if(session.changing&&seq==session.switch_seq)session.changing=0;
}
static int relay_only(int notify){
    const uint8_t *saved;
    uint32_t size;
    int result=0;
    if(rd_direct_retry(session.direct,~(ULONGLONG)0,&saved,&size))
        result=rd_connection_send(session.peer,RD_MSG_SCREEN_FRAME,saved,size);
    rd_direct_close(&session.direct);
    uint8_t off=RD_ICE_OFF;
    return result||(notify&&rd_connection_send(session.peer,RD_MSG_DIRECT,&off,1));
}
static int media_signal(rd_connection *c,const uint8_t *p,size_t n){
    if(!rd_windows_peer(c)||!n)return -1;
    if(p[0]==RD_ICE_OFF&&n==1)return relay_only(0);
    if(p[0]==RD_ICE_WANT&&n==1&&!session.direct_requested){
        session.direct_requested=1;
        if(!session.direct_allowed)return relay_only(1);
        uint8_t signal[RD_DIRECT_KEY+1]={RD_ICE_ACCEPT};
        if(BCryptGenRandom(NULL,signal+1,RD_DIRECT_KEY,BCRYPT_USE_SYSTEM_PREFERRED_RNG))return relay_only(1);
        session.direct=rd_direct_open(1,signal+1,local_only?NULL:registration.net.relay,local_only);
        int rc=session.direct?rd_connection_send(c,RD_MSG_DIRECT,signal,sizeof(signal)):relay_only(1);
        SecureZeroMemory(signal,sizeof(signal));
        return rc;
    }
    if(p[0]==RD_ICE_SDP&&session.direct)
        return rd_direct_answer(session.direct,p,n)?relay_only(1):0;
    return p[0]==RD_ICE_SDP?0:-1;
}

static int message(rd_connection *c,const rd_message_header *h,const void *data,void *ctx) {
    (void)ctx;
    if (session.stopped || session.peer!=c) return -1;
    if (h->type==RD_MSG_DISCONNECT) return -1;
    if(session.proof_pending){
        if(h->type!=RD_MSG_DEVICE||rd_device_receive(c,data,h->payload_size,&session.viewer)<0){
            record_event(RD_EVENT_DEVICE_BLOCK,0);
            stop_session(L"Устройство не прошло проверку.");return -1;
        }
        session.proof_pending=0;
        session.identified=h->payload_size==RD_PROOF_BYTES;
        session.announced=1;record_event(RD_EVENT_REQUEST,0);
        controls();return 0;
    }
    if(h->type==RD_MSG_DEVICE)return -1;
    if(h->type==RD_MSG_SWITCH_LOGIN&&!h->payload_size&&rd_login_method(c)==RD_REQUEST&&rd_can_switch(c)){
        /* If a local decision crossed the switch in transit, keep that decision. */
        if(c->authenticated||session.owner_confirmed)return 0;
        if(rd_switch_ack_peer(c)&&rd_connection_send(c,RD_MSG_SWITCH_LOGIN,NULL,0))return -1;
        session.redial=1;stop_session(L"Ожидается вход по паролю.");return 0;
    }
    if(h->type==RD_MSG_PASSWORD_LOGIN) {
        int method=rd_login_method(c);
        if(h->payload_size||session.files_only||session.login||!rd_login_supported(c)||
            (method!=RD_TEMPORARY&&method!=RD_PERSONAL))return -1;
        session.login=1;
        password_access();
        if(!c->authenticated)controls();
        return 0;
    }
    if (!c->authenticated && !session.files_only && !session.login && h->type==RD_MSG_FILE_SESSION && !h->payload_size) {
        if(session.owner_confirmed||rd_login_method(c)==RD_REQUEST||!(session.viewer.mask&RD_ACCESS_EXCHANGE))return -1;
        session.files_only=1;
        select_profile(PROFILE_VIEW);
        password_access();
        if(c->authenticated)return 0;
        controls();
        wchar_t request[190];
        wcscpy(request,L"Разрешить обмен файлами и сообщениями без показа экрана?");
        if(!session.otp_pending)status(request);
        return 0;
    }
    if(!c->authenticated && session.otp_pending==1 && h->type==RD_MSG_TOTP_CODE) {
        if(h->payload_size!=6 || rd_otp_verify(data)) {
            failed_login(RD_EVENT_OTP_DENY);
            stop_session(L"Код не принят. Вход заблокирован.");
            return -1;
        }
        session.otp_pending=0;
        if(session.owner_confirmed)grant_access();else password_access();
        if(c->authenticated)return 0;
        session.last_seen=GetTickCount64();
        controls();
        status(session.files_only?L"Код подтверждён. Разрешить только файлы и чат?":
               L"Код подтверждён. Разрешить показ с переключением мониторов?");
        return 0;
    }
    if (!c->authenticated) return -1;
    if(session.files_only && h->type!=RD_MSG_FILE_TRANSFER && h->type!=RD_MSG_FILE_DATA &&
        h->type!=RD_MSG_FILE_STATE && h->type!=RD_MSG_PING && h->type!=RD_MSG_CHAT) return -1;
    session.last_seen = GetTickCount64();
    if(h->type==RD_MSG_CHAT||h->type==RD_MSG_FILE_DATA||h->type==RD_MSG_FILE_TRANSFER||
       h->type==RD_MSG_SELECT_DISPLAY||h->type==RD_MSG_CLIPBOARD)session.activity=session.last_seen;
    const uint8_t *p = data;
    switch (h->type) {
    case RD_MSG_SELECT_DISPLAY: {
        if(h->payload_size>1 || !monitor_count)return -1;
        int next=h->payload_size?(int)p[0]-1:(session.monitor.index+1)%monitor_count;
        if(next!=session.monitor.index && monitor_count>1 && !swap_monitor(next))return 0;
        uint8_t denied=0;
        return rd_connection_send(c,RD_MSG_DISPLAY_CHANGED,&denied,1);
    }
    case RD_MSG_SOUND_REQUEST:
        if (h->payload_size!=1 || p[0]>1) return -1;
        if (!p[0]) rd_sound_close(&session.audio);
        else if (!session.audio && (session.access & RD_ACCESS_SOUND)) {
            session.audio=rd_sound_open();
            if (!session.audio) {
                CheckDlgButton(panel,1117,BST_UNCHECKED);
                grant_access();
                status(L"Звук недоступен. Проверьте устройство воспроизведения.");
            }
        }
        return 0;
    case RD_MSG_AI_COMMAND: {
        if(h->payload_size<=4)return -1;
        uint8_t reply[5]={0};
        memcpy(reply,data,4);
        rd_call call={0};
        if(!(session.access&RD_ACCESS_AI)||session.inspection||session.approved_until||
           !session.width||!session.height||session.changing||
           rd_parse_call(p+4,h->payload_size-4,session.width,session.height,&call)||
           call.tool<=RD_SCREENSHOT||call.tool==RD_STOP_AGENT||call.tool==RD_MONITORS||
           (call.tool>=RD_SELECT_MONITOR&&!rd_agent_peer(c)))
            return rd_connection_send(c,RD_MSG_AI_RESPONSE,reply,sizeof(reply));
        release_input();
        HWND before=GetForegroundWindow();
        if(rd_scope_permits(&session.scope,&call,&session.monitor,session.width,session.height)&&
           rd_call_confirm(root(),&call)&&!session.stopped&&(session.access&RD_ACCESS_AI)&&
           (call.tool==RD_WAIT_WINDOW||call.tool==RD_SELECT_MONITOR||call.tool==RD_OPEN||before==GetForegroundWindow())&&
           rd_scope_permits(&session.scope,&call,&session.monitor,session.width,session.height)){
            session.approved=call;
            memcpy(&session.ticket,p,4);
            session.approved_target=GetForegroundWindow();
            session.approved_until=GetTickCount64()+3500;
            SecureZeroMemory(&call,sizeof(call));
            return rd_connection_send(c,RD_MSG_AI_CONFIRM,reply,5);
        }
        record_event(RD_EVENT_AGENT_DENY,call.tool+1);
        SecureZeroMemory(&call,sizeof(call));
        status(L"Запрос ИИ-агента отклонён.");
        return rd_connection_send(c,RD_MSG_AI_RESPONSE,reply,5);
    }
    case RD_MSG_AI_COMMIT: {
        if(h->payload_size!=5||p[4]>1)return -1;
        uint8_t reply[5]={0};
        memcpy(reply,p,4);
        if(session.approved_until&&!memcmp(&session.ticket,p,4)){
            int current=session.approved_until>=GetTickCount64()&&
                session.approved_target==GetForegroundWindow();
            session.approved_until=0;
            rd_call *call=&session.approved;
            int sent=0;
            if(current&&p[4]==1&&(session.access&RD_ACCESS_AI)&&!session.changing&&
               rd_scope_permits(&session.scope,call,&session.monitor,session.width,session.height)){
                release_input();
                if(call->tool>=RD_ACTIVE_WINDOW&&call->tool<=RD_WAIT_WINDOW){
                    if(!rd_inspect_begin(&session.inspection,&session.scope,call,&session.monitor,
                                        session.width,session.height,session.ticket)){
                        status(L"ИИ-агент ожидает результат для разрешённого окна.");
                        SecureZeroMemory(call,sizeof(*call));return 0;
                    }
                }else if(call->tool==RD_SELECT_MONITOR){
                    int next=call->x-1;
                    if(next==session.monitor.index)reply[4]=1;
                    else if(next>=0&&next<monitor_count){
                        session.agent_switch=1;
                        sent=!swap_monitor(next);
                        session.agent_switch=0;reply[4]=(uint8_t)sent;
                    }
                }else if(call->tool>=RD_MOVE&&call->tool<=RD_OPEN){
                    reply[4]=!rd_call_execute(call,session.input,session.width,session.height,apply_input);
                }
                release_input();session.prev_len=0;
            }
            unsigned tool=sent?RD_SELECT_MONITOR:call->tool;
            wchar_t action[140];
            swprintf(action,140,L"ИИ-агент · %hs · %ls",rd_tool_name(tool),
                     reply[4]?L"выполнено":L"отменено");
            record_event(reply[4]?RD_EVENT_AGENT_OK:RD_EVENT_AGENT_DENY,tool+1);
            status(action);
            SecureZeroMemory(call,sizeof(*call));
            if(sent)return 0;
        }
        return rd_connection_send(c,RD_MSG_AI_RESPONSE,reply,5);
    }
    case RD_MSG_TYPE_TEXT: {
        /* Text uses the same local authorization and protected-window checks as keys.
         * Never route a software keyboard through the clipboard. */
        if(!rd_phone_peer(c)||!h->payload_size||h->payload_size>1024||
           memchr(data,0,h->payload_size))return -1;
        if(!(session.access&RD_ACCESS_CONTROL)||session.changing||!session.input)return 0;
        HWND target=GetForegroundWindow();
        if(!target||GetAncestor(target,GA_ROOTOWNER)==root())return 0;
        char text[1025];
        memcpy(text,data,h->payload_size);text[h->payload_size]=0;
        session.activity=GetTickCount64();
        rd_input_text(session.input,text);
        SecureZeroMemory(text,sizeof(text));
        return 0;
    }
    case RD_MSG_INPUT: {
        rd_input_event e;
        if (rd_input_unpack(data,h->payload_size,&e)) return -1;
        if(session.access&RD_ACCESS_CONTROL)session.activity=GetTickCount64();
        apply_input(&e);
        return 0;
    }
    case RD_MSG_RELEASE:
        release_input();
        return 0;
    case RD_MSG_DIRECT:
        return media_signal(c,p,h->payload_size);
    case RD_MSG_VIDEO_FORMAT:
        if(!rd_windows_peer(c)||h->payload_size!=1||(p[0]&~(RD_FRAME_FLAG_AVC|RD_FRAME_FLAG_HEVC)))return -1;
        if(session.allowed_formats!=p[0]){
            rd_video_close(&session.encoder);
            session.allowed_formats=p[0];session.prev_len=0;
        }
        return 0;
    case RD_MSG_QUALITY:
        if (h->payload_size!=2 || p[0]<20 || p[0]>95 || !p[1] || p[1]>(rd_fast_peer(c)?60:30)) return -1;
        session.quality=p[0];
        session.fps=p[1];
        session.prev_len=0;
        return 0;
    case RD_MSG_ACK: {
        uint32_t seq;
        if (h->payload_size!=sizeof(seq)) return -1;
        memcpy(&seq,data,sizeof(seq));
        seq=ntohl(seq);
        frame_acked(seq);
        return 0;
    }
    case RD_MSG_PING:
        return h->payload_size==8 ? rd_connection_send(c,RD_MSG_PONG,data,8) : -1;
    case RD_MSG_FILE_TRANSFER:
    case RD_MSG_FILE_DATA:
    case RD_MSG_FILE_STATE:
        if (!(session.access & RD_ACCESS_EXCHANGE)) return 0;
        if (h->type==RD_MSG_FILE_TRANSFER) release_input();
        return rd_file_message(&session.file,root(),c,h->type,data,h->payload_size,status);
    case RD_MSG_CLIPBOARD:
    case RD_MSG_CHAT:
        if (h->type!=RD_MSG_CHAT && !(session.access & RD_ACCESS_EXCHANGE)) return 0;
        release_input();
        if (rd_exchange_receive(root(),c,h->type,data,h->payload_size)<0)
            status(L"Не удалось принять текст.");
        session.last_seen = GetTickCount64();
        return 0;
    default:
        return -1;
    }
}

static int host_ensure_buffer(uint8_t **buf, size_t *cap, size_t need) {
    if (*cap >= need) return 0;
    uint8_t *grown = realloc(*buf, need);
    if (!grown) return -1;
    *buf = grown;
    *cap = need;
    return 0;
}

/* Sample at pixel centres so small labels survive downscaling a large desktop. */
static void host_scale_bgra(const uint8_t *src, uint32_t sw, uint32_t sh,
                            uint8_t *dst, uint32_t dw, uint32_t dh) {
    for (uint32_t y = 0; y < dh; y++) {
        uint32_t v=(uint32_t)((uint64_t)(2*y+1)*sh*128/dh-128),sy=v>>8,fy=v&255;
        const uint8_t *top=src+(size_t)sy*sw*4,*bottom=src+(size_t)min(sy+1,sh-1)*sw*4;
        uint8_t *out=dst+(size_t)y*dw*4;
        for (uint32_t x = 0; x < dw; x++) {
            uint32_t u=(uint32_t)((uint64_t)(2*x+1)*sw*128/dw-128),fx=u&255;
            unsigned a=4*(u>>8),b=4*min((u>>8)+1,sw-1);
            for(unsigned k=0;k<3;k++){
                unsigned t=top[a+k]*(256-fx)+top[b+k]*fx;
                unsigned d=bottom[a+k]*(256-fx)+bottom[b+k]*fx;
                *out++=(uint8_t)((t*(256-fy)+d*fy+32768)>>16);
            }
            *out++=255;
        }
    }
}

static int same_monitor(void) {
    rd_monitor_info current[16];
    rd_monitor_info *m=&session.monitor;
    if (rd_screen_get_monitors(current,16)<=m->index) return 0;
    rd_monitor_info *n=current+m->index;
    return n->x==m->x && n->y==m->y && n->width==m->width && n->height==m->height;
}

static int swap_monitor(int index) {
    rd_monitor_info current[16];
    if(index<0||index>=monitor_count||session.changing||session.files_only ||
       !session.peer||!session.peer->authenticated||session.stopped||
       rd_screen_get_monitors(current,16)!=monitor_count)return -1;
    rd_monitor_info *m=&current[index],*old=&monitors[index];
    if(m->x!=old->x||m->y!=old->y||m->width!=old->width||m->height!=old->height)return -1;
    rd_screen_config cfg={.monitor_index=index,.preferred_backend=RD_SCREEN_GDI,
        .output_format=RD_FRAME_BGRA32,.capture_cursor=show_cursor&&!rd_phone_peer(session.peer)};
    rd_screen_capture *capture=rd_screen_create(&cfg);
    size_t bytes;
    if(!capture || !rd_bgra_size(m->width,m->height,&bytes) ||
       host_ensure_buffer(&session.pixels,&session.pixel_cap,bytes)) {
        rd_screen_destroy(capture);return -1;
    }
    release_input();
    if(session.agent_switch){
        unsigned char reply[5]={0};
        memcpy(reply,&session.ticket,4);reply[4]=1;
        rd_connection_send(session.peer,RD_MSG_AI_RESPONSE,reply,sizeof(reply));
    }
    rd_inspect_cancel(&session.inspection);
    rd_scope_clear(&session.scope);
    CheckDlgButton(panel,1107,BST_UNCHECKED);
    rd_screen_destroy(session.capture);
    session.capture=capture;
    rd_video_close(&session.encoder);
    rd_record_finish(&incoming_video);
    session.monitor=*m;
    session.width=session.height=0;
    session.changing=1;
    session.switch_seq=session.seq+1;
    session.prev_len=0;
    grant_access();
    uint8_t display=(uint8_t)(index+1);
    /* An old monitor's last frame must precede DISPLAY_CHANGED on the viewer. */
    if((rd_direct_pending(session.direct)&&relay_only(1))||
       rd_connection_send(session.peer,RD_MSG_DISPLAY_CHANGED,&display,1))
        stop_session(L"Соединение прервано.");
    return 0;
}

static void host_on_tick(void) {
    if (session.stopped) return;
    ULONGLONG now=GetTickCount64();
    if (session.approved_until && session.approved_until<now) {
        record_event(RD_EVENT_AGENT_EXPIRE,session.approved.tool+1);
        session.approved_until=0;
        SecureZeroMemory(&session.approved,sizeof(session.approved));
    }
    if (!session.peer || !session.peer->authenticated) {
        if(session.peer && now-session.last_seen>CONSENT_TIMEOUT)
            stop_session(L"Время ожидания истекло.");
        return;
    }
    if(registration.policy.idle_minutes && now-session.activity>=registration.policy.idle_minutes*60000ULL) {
        stop_session(L"Сеанс завершён из-за бездействия.");return;
    }
    if (now-session.last_seen>120000) {
        stop_session(L"Нет ответа от участника.");
        return;
    }
    if((session.access&RD_ACCESS_AI)&&!rd_scope_valid(&session.scope)){
        CheckDlgButton(panel,1107,BST_UNCHECKED);grant_access();
        status(L"Выбранное окно закрыто. Доступ ИИ отключён.");
    }
    if(session.inspection){
        unsigned tool=0;
        int result=rd_inspect_result(&session.inspection,session.peer,&tool);
        if(result){
            record_event(result>0?RD_EVENT_AGENT_OK:RD_EVENT_AGENT_DENY,tool+1);
            status(result>0?L"Результат передан ИИ.":L"Не удалось выполнить запрос ИИ.");
        }
    }
    if(session.access&RD_ACCESS_EXCHANGE)rd_file_tick(&session.file,session.peer,status);
    if(session.files_only) return;
    if (rd_sound_send(session.audio,session.peer)) {
        CheckDlgButton(panel,1117,BST_UNCHECKED);
        grant_access();
        status(L"Передача звука остановлена.");
    }
    if(session.direct){
        uint8_t signal[RD_DIRECT_SIGNAL];
        int n=rd_direct_offer(session.direct,signal);
        if(n<0){if(relay_only(1))return;}
        else if(n&&rd_connection_send(session.peer,RD_MSG_DIRECT,signal,n))return;
        uint32_t ack=rd_direct_get_ack(session.direct);
        if(ack)frame_acked(ack);
        const uint8_t *saved;uint32_t size;
        if(rd_direct_retry(session.direct,now,&saved,&size)){
            if(rd_connection_send(session.peer,RD_MSG_SCREEN_FRAME,saved,size)||relay_only(1))
                stop_session(L"Соединение прервано.");
            return;
        }
        if(rd_direct_pending(session.direct)||(rd_direct_ready(session.direct)&&session.seq!=session.acked))return;
    }
    if(session.seq-session.acked>=(unsigned)rd_pacing_window(&session.pace) || session.peer->queued ||
       session.in_flight[0]+session.in_flight[1]+session.in_flight[2]>=196608 ||
       now-session.last_frame < (unsigned)(1000/rd_pacing_fps(&session.pace,session.fps)))return;
    if (now-session.last_display_check>1000) {
        session.last_display_check=now;
        if (!same_monitor()) {
            stop_session(L"Изменились параметры экрана. Подключитесь заново.");
            return;
        }
    }
    session.last_frame=now;
    if(show_cursor&&rd_phone_peer(session.peer)&&!session.changing) {
        CURSORINFO ci={.cbSize=sizeof(ci)};
        uint16_t pos[3]={0};
        if(GetCursorInfo(&ci)&&(ci.flags&CURSOR_SHOWING)) {
            int x=ci.ptScreenPos.x-session.monitor.x,y=ci.ptScreenPos.y-session.monitor.y;
            if(x>=0&&y>=0&&x<(int)session.monitor.width&&y<(int)session.monitor.height) {
                pos[0]=htons(session.monitor.index+1);
                pos[1]=htons((uint16_t)MulDiv(x,65535,max(1,(int)session.monitor.width-1)));
                pos[2]=htons((uint16_t)MulDiv(y,65535,max(1,(int)session.monitor.height-1)));
            }
        }
        if(memcmp(pos,session.pointer,sizeof(pos))) {
            memcpy(session.pointer,pos,sizeof(pos));
            if(rd_connection_send(session.peer,RD_MSG_CURSOR,pos,sizeof(pos)))return;
        }
    }
    rd_frame_info info={0};
    if (rd_screen_capture_frame(session.capture,&info,session.pixels,session.pixel_cap) ||
        !info.width || !info.height || info.stride!=info.width*4 ||
        (size_t)info.stride*info.height>session.pixel_cap) {
        stop_session(L"Нет доступа к экрану.");
        return;
    }
    const uint8_t *frame=session.pixels;
    unsigned w=info.width,h=info.height;
    unsigned extent=max(w,h);
    if (extent>RD_MAX_DIM) {
        w=max(1u,w*RD_MAX_DIM/extent);
        h=max(1u,h*RD_MAX_DIM/extent);
        if (host_ensure_buffer(&session.scaled,&session.scaled_cap,(size_t)w*h*4)) goto fail;
        host_scale_bgra(frame,info.width,info.height,session.scaled,w,h);
        frame=session.scaled;
    }
    size_t bytes=(size_t)w*h*4;
    if(incoming_video&&rd_record_tick(incoming_video,now)) {
        rd_record_finish(&incoming_video);
        status(L"Запись прервана. Проверьте свободное место.");
    }
    if (session.prev_len==bytes && !memcmp(frame,session.previous,bytes)) return;
    if (host_ensure_buffer(&session.previous,&session.prev_cap,bytes)) goto fail;
    memcpy(session.previous,frame,bytes);
    session.prev_len=bytes;
    size_t n=0;
    int quality=rd_pacing_quality(&session.pace,session.quality);
    const unsigned char *packet=NULL;unsigned size=0;
    session.seq++;
    if(session.allowed_formats&&!record_in&&!incoming_video){
        if(!rd_video_encode(&session.encoder,session.allowed_formats,frame,w,h,session.fps,quality,
                            session.seq,now*1000,&packet,&size)){
            session.allowed_formats=0;
            rd_video_close(&session.encoder);
        }
    }
    if(!packet){
        rd_video_close(&session.encoder);
        if(rd_frame_encode(&session.jpeg,frame,w,h,quality,session.seq,now*1000,&n))goto fail;
        packet=session.jpeg.pixels;
    }else n=size;
    if ((session.changing||session.seq-session.acked!=1||
         !rd_direct_send(session.direct,session.seq,packet,(uint32_t)n,GetTickCount64()))&&
        rd_connection_send(session.peer,RD_MSG_SCREEN_FRAME,packet,(uint32_t)n)) {
        stop_session(L"Соединение прервано.");
        return;
    }
    if(session.seq==1&&record_in) {
        incoming_video=rd_auto_record(1,w,h,now);
        status(incoming_video?L"Идёт запись входящего сеанса в папку «Видео».":L"Не удалось начать запись.");
    }
    if(incoming_video&&rd_record_write(incoming_video,session.jpeg.pixels+RD_FRAME_WIRE_HEADER_SIZE,
            n-RD_FRAME_WIRE_HEADER_SIZE,w,h,now)){
        rd_record_finish(&incoming_video);status(L"Запись остановлена.");
    }
    rd_pacing_sent(&session.pace,session.seq,now);
    session.in_flight[session.seq%3]=(uint32_t)n;
    session.width=(int)w;
    session.height=(int)h;
    return;
fail:
    stop_session(L"Не удалось подготовить кадр.");
}

static int prepare_view(void) {
    int index=0;
    for(int i=0;i<monitor_count;i++)if(monitors[i].is_primary)index=i;
    if(index<0||index>=monitor_count)return -1;
    session.monitor=monitors[index];
    rd_screen_config capture={.monitor_index=index,.preferred_backend=RD_SCREEN_GDI,
                              .output_format=RD_FRAME_BGRA32,.capture_cursor=show_cursor&&!rd_phone_peer(session.peer)};
    session.capture=rd_screen_create(&capture);
    session.input=rd_input_create(NULL);
    size_t bytes;
    if(!session.capture || !session.input || !same_monitor() ||
       !rd_bgra_size(session.monitor.width,session.monitor.height,&bytes) ||
       host_ensure_buffer(&session.pixels,&session.pixel_cap,bytes))return -1;
    return 0;
}

static void destroy_server(void) {
    rd_inspect_cancel(&session.inspection);
    rd_scope_clear(&session.scope);
    rd_record_finish(&incoming_video);
    int used=session.peer!=NULL || session.access;
    if(used)rd_chat_close();
    UnregisterHotKey(panel,1);
    if(session.agent_hotkey)UnregisterHotKey(panel,2);
    if(session.announced&&!session.redial)record_event(session.access?RD_EVENT_END:RD_EVENT_DENIED,0);
    rd_sound_close(&session.audio);
    rd_file_close(&session.file);
    release_input();
    rd_transport_destroy(session.server);
    rd_screen_destroy(session.capture);
    rd_input_destroy(session.input);
    free(session.pixels);
    free(session.scaled);
    free(session.previous);
    rd_direct_close(&session.direct);
    rd_video_close(&session.encoder);
    rd_image_free(&session.jpeg);
    if(discovery!=INVALID_SOCKET)closesocket(discovery);
    discovery=INVALID_SOCKET;
    int lock=session.lock_on_end;
    SecureZeroMemory(&session,sizeof(session));
    /* Only the local owner may opt in. Never lock the live workstation in a loopback test. */
    if(lock&&!local_only&&!rd_background_blocked()&&!LockWorkStation())
        status(L"Не удалось заблокировать Windows после сеанса.");
    SetDlgItemTextW(panel,1104,L"");
    if(used)select_profile(PROFILE_VIEW);
    controls();
}

static unsigned __stdcall register_host(void *unused) {
    (void)unused;
    registration.network_error=rd_network_load(&registration.net);
    if(registration.network_error)return 0;
    if(rd_policy_read(&registration.policy)<0){registration.network_error=-2;return 0;}
    if(rd_password_key(device_id,registration.password,registration.key))return 0;
    rd_transport_config cfg;
    rd_transport_config_default(&cfg);
    cfg.port=listen_port;
    cfg.bind_address=local_only?"127.0.0.1":NULL;
    if(*registration.net.relay) {
        rd_id_room(device_id,registration.room);
        if(rd_network_route(&registration.net,device_id,1,local_only,&cfg))return 0;
        cfg.relay_room=registration.room;
        cfg.register_id=1;
    }
    cfg.pairing_key=registration.key;
    cfg.device_protocol=1;
    cfg.allow_requests=registration.policy.requests;
    cfg.personal_key=registration.policy.has_key?registration.policy.key:NULL;
    cfg.single_peer=1;
    cfg.is_server=1;
    cfg.on_connect=connected;
    cfg.on_disconnect=disconnected;
    cfg.on_message=message;
    registration.server=rd_transport_create(&cfg);
    return 0;
}

/* The worker owns registration until its thread handle signals. After that,
 * the UI thread alone drives the transport and any dialogs it creates. */
static void retire(int renew) {
    if(worker) {
        discard_worker=1;
        return;
    }
    if(session.server)destroy_server();
    if(renew) {
        SecureZeroMemory(&registration,sizeof(registration));
        issued=0;
    }
    retry_after=0;
}
static void registration_tick(void) {
    ULONGLONG now=GetTickCount64();
    if(worker) {
        if(WaitForSingleObject(worker,0)!=WAIT_OBJECT_0)return;
        CloseHandle(worker);
        worker=NULL;
        if(discard_worker || suspended || !accepting || closing) {
            discard_worker=0;
            rd_transport_destroy(registration.server);
            retire(1);
            return;
        }
        session.server=registration.server;
        registration.server=NULL;
        if(session.server && !*registration.net.relay) {
            discovery=rd_discovery_open(local_only);
            if(discovery==INVALID_SOCKET)destroy_server();
        }
        if(!session.server) {
            status(registration.network_error==-2?L"Не удалось прочитать параметры доступа. Вход заблокирован.":registration.network_error==RD_NETWORK_MISSING ? L"Откройте настройки сети и укажите сервер ID для подключения через интернет." :
                registration.network_error ? L"Проверьте адрес сервера ID в настройках сети." :
                *registration.net.relay ? L"Сервер ID недоступен или ID занят. Повтор через 10 секунд." :
                L"Не удалось начать приём запросов. Закройте второй экземпляр приложения.");
            retry_after=now+10000;
            controls();
            return;
        }
        session.quality=80;
        session.fps=20;
        SetDlgItemTextA(panel,1104,registration.password);
        status(registration.policy.automatic==RD_POLICY_FULL?L"С паролем — полный доступ. Без пароля требуется ваше разрешение.":
               registration.policy.automatic==RD_POLICY_CONTROL?L"Вход по паролю разрешает просмотр и управление.":
               registration.policy.automatic==RD_POLICY_VIEW?L"Вход по паролю разрешает просмотр экрана.":
               L"Каждый запрос требует вашего разрешения.");
        controls();
    }
    if(rd_background_blocked()) {
        if(session.server){retire(1);status(L"Приём приостановлен. Проверьте блокировку ПК и состояние службы.");}
        return;
    }
    if(suspended || !accepting || closing||now<cooldown_until)return;
    if(!session.server) {
        if(now<retry_after || (!IsWindowVisible(panel)&&!rd_background_receiving()))return;
        if(!issued || now-issued>=RD_ID_TTL) {
            if(rd_password_new(registration.password)) {
                status(L"Не удалось создать пароль.");retry_after=now+10000;return;
            }
            issued=now;
        }
        worker=(HANDLE)_beginthreadex(NULL,0,register_host,NULL,0,NULL);
        if(!worker){status(L"Ошибка запуска регистрации.");retry_after=now+10000;}
        return;
    }
    if(!session.peer && now-issued>=RD_ID_TTL) {
        retire(1);
        return;
    }
    if(!session.peer && discovery!=INVALID_SOCKET)
        rd_discovery_tick(discovery,device_id,rd_transport_listening_port(session.server));
    int rc=rd_transport_poll_server(session.server);
    if(now<cooldown_until) {
        retire(0);
        status(L"Несколько неудачных попыток входа. Приём возобновится через 10 секунд.");
        return;
    }
    if(!rc && !session.stopped)host_on_tick();
    if(rc || session.stopped) {
        int redial=session.redial&&!session.access&&now-issued<RD_ID_TTL;
        int rotate=!redial&&(session.stopped || session.peer || session.access);
        if(!rotate)status(L"Повторное подключение к серверу ID…");
        retire(rotate);
        retry_after=now+(redial?25:rotate?1400:800);
    }
}
enum { NET_LAN=1603, NET_AUTO=1604, NET_CUSTOM=1605 };
static void network_mode(HWND w) {
    int custom=IsDlgButtonChecked(w,NET_CUSTOM)==BST_CHECKED;
    int saved=GetWindowLongPtrW(w,DWLP_USER)==NET_CUSTOM;
    ShowWindow(GetDlgItem(w,1601),custom?SW_SHOW:SW_HIDE);
    EnableWindow(GetDlgItem(w,1601),custom);
    SetDlgItemTextW(w,1602,custom?
        (saved?L"Адреса скрыты. Оставьте поле пустым, чтобы сохранить текущие настройки.":
               L"Вставьте адрес сервера или два адреса через запятую. Ввод скрыт."):
        IsDlgButtonChecked(w,NET_LAN)?L"Поиск по ID будет работать только в одной сети.":
            L"Программа автоматически выберет доступный сервер ID.");
}
static INT_PTR CALLBACK network_proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    INT_PTR color=rd_colors(m,a,b,PAPER);
    if(color)return color;
    if(m==WM_INITDIALOG) {
        rd_brand_window(w);
        rd_textfont(GetDlgItem(w,1500),20,600);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(w,IDCANCEL),RD_SECONDARY,0,PAPER);
        SendDlgItemMessageW(w,1601,EM_SETLIMITTEXT,528,0);
        SendDlgItemMessageW(w,1601,EM_SETCUEBANNER,TRUE,(LPARAM)L"Новый адрес сервера");
        /* Saved endpoints stay out of edit controls, including their undo buffers. */
        rd_network net;
        int bundled=!rd_network_default(&net);
        int rc=rd_network_personal(&net);
        int current=!rc?(*net.relay?NET_CUSTOM:NET_LAN):
                    rc==RD_NETWORK_MISSING && bundled?NET_AUTO:0;
        int selected=current?current:NET_CUSTOM;
        SetWindowLongPtrW(w,DWLP_USER,current);
        EnableWindow(GetDlgItem(w,NET_AUTO),bundled);
        CheckDlgButton(w,selected,BST_CHECKED);
        network_mode(w);
        SetFocus(GetDlgItem(w,selected==NET_CUSTOM?1601:selected));
        return FALSE;
    }
    if(m==WM_COMMAND && LOWORD(a)>=NET_LAN && LOWORD(a)<=NET_CUSTOM) {
        network_mode(w);
        return TRUE;
    }
    if(m==WM_CLOSE || (m==WM_COMMAND && LOWORD(a)==IDCANCEL)) {
        EndDialog(w,IDCANCEL);return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==IDOK) {
        int mode=IsDlgButtonChecked(w,NET_LAN)?NET_LAN:
                 IsDlgButtonChecked(w,NET_AUTO)?NET_AUTO:NET_CUSTOM;
        char address[544]={0};
        if(mode==NET_CUSTOM)GetDlgItemTextA(w,1601,address,sizeof(address));
        if(!*address && GetWindowLongPtrW(w,DWLP_USER)==mode) {
            EndDialog(w,IDCANCEL);
            return TRUE;
        }
        rd_network net={0};
        if(mode==NET_CUSTOM && (!*address || rd_network_parse(address,&net))) {
            SetDlgItemTextW(w,1602,L"Проверьте адрес сервера. Два адреса разделите запятой.");
            SetFocus(GetDlgItem(w,1601));
            return TRUE;
        }
        if(rd_network_save(mode==NET_AUTO?NULL:&net)) {
            SetDlgItemTextW(w,1602,L"Не удалось сохранить настройки сервера.");
            return TRUE;
        }
        EndDialog(w,IDOK);return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK host_proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        panel=hwnd;
        embedded=!!(GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_CHILD);
        style_share();
        listen_port=(uint16_t)l;
        if(rd_transport_init() || rd_id_load(device_id)) {
            device_id[0]=0;
            status(L"Не удалось получить ID. Проверьте доступ к локальному профилю.");
        } else {
            wchar_t name[80];
            swprintf(name,80,L"Local\\RemoteDesktop.ID.%hs",device_id);
            instance=CreateMutexW(NULL,FALSE,name);
            accepting=!outgoing && instance && GetLastError()!=ERROR_ALREADY_EXISTS;
            SetDlgItemTextA(hwnd,1101,device_id);
            status(accepting?L"Ожидание регистрации ID…":L"Для входящих подключений используйте первое окно.");
        }
        controls();
        SetTimer(hwnd,42,12,NULL);
        return TRUE;
    }
    if((msg==WM_TIMER && w==42) || (msg==RD_SOCKET_EVENT && session.peer && w==session.peer->socket)) {
        static ULONGLONG second;
        if(embedded && session.peer && second!=GetTickCount64()/1000) {
            second=GetTickCount64()/1000;
            RECT r={0,0,rd_px(panel,345),rd_px(panel,104)};
            InvalidateRect(panel,&r,FALSE);
        }
        if(!ticking && (session.peer || IsWindowEnabled(root()))) {
            ticking=1;
            registration_tick();
            ticking=0;
            if(closing)PostMessageW(root(),WM_CLOSE,0,0);
        }
        return TRUE;
    }
    if (msg==WM_DESTROY) {
        KillTimer(hwnd,42);
        closing=1;
        if(worker) {
            WaitForSingleObject(worker,INFINITE);
            CloseHandle(worker);worker=NULL;
            rd_transport_destroy(registration.server);
        }
        if(session.server)destroy_server();
        if(instance)CloseHandle(instance);
        SecureZeroMemory(&registration,sizeof(registration));
        UnregisterHotKey(hwnd,1);UnregisterHotKey(hwnd,2);panel=NULL;
        return FALSE;
    }
    if (msg==WM_PAINT) { paint_share();return TRUE; }
    if (msg==WM_SIZE && panel && GetDlgItem(hwnd,1101)) arrange();
    if (msg==WM_ERASEBKGND) return TRUE;
    INT_PTR color=rd_colors(msg,w,l,embedded?PAPER:SIDE);
    if (color) return color;
    if(msg==WM_HOTKEY&&w==2&&session.server){
        if(session.access&RD_ACCESS_AI){
            CheckDlgButton(hwnd,1107,BST_UNCHECKED);grant_access();
            status(L"Доступ ИИ отключён. Сеанс продолжается.");
        }
        return TRUE;
    }
    if (msg==WM_HOTKEY && session.server) { stop_session(L"Сеанс остановлен."); return TRUE; }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        if (embedded) {
            if(session.peer) stop_session(L"Показ завершён.");
            return TRUE;
        }
        if(!rd_share_stop())EndDialog(hwnd,0);
        return TRUE;
    }
    if (msg==WM_COMMAND) {
        int id=LOWORD(w);
        if(id==1137&&session.peer&&session.peer->authenticated&&rd_agent_peer(session.peer)&&
           !session.files_only&&!ticking){
            ticking=1;release_input();
            if(session.access&RD_ACCESS_AI){
                CheckDlgButton(panel,1107,BST_UNCHECKED);grant_access();
            }
            if(rd_scope_pick(root(),&session.scope,&session.monitor))
                status(session.scope.window?L"Для ИИ выбрано одно окно. Включите ИИ и откройте это окно.":
                    L"Выбран весь экран. Для доступа снова включите ИИ.");
            ticking=0;controls();return TRUE;
        }
        if(id==1136&&session.identified&&session.peer&&session.peer->authenticated&&!ticking){
            rd_device copy=session.viewer;
            ticking=1;
            int changed=rd_devices_dialog(root(),&copy);
            ticking=0;
            if(changed&&session.peer&&session.peer->authenticated&&!session.stopped&&
               !memcmp(copy.key,session.viewer.key,sizeof(copy.key))){
                session.viewer=copy;
                if(!copy.mask){
                    record_event(RD_EVENT_DEVICE_BLOCK,0);
                    stop_session(L"Владелец заблокировал устройство.");return TRUE;
                }
                controls();grant_access();
            }
            return TRUE;
        }
        if(id==1123 && HIWORD(w)==CBN_SELCHANGE) {
            int profile=(int)SendDlgItemMessageW(panel,1123,CB_GETCURSEL,0,0);
            if(profile>=PROFILE_VIEW&&profile<=PROFILE_FULL) {
                select_profile(profile);
                if(session.peer && session.peer->authenticated)grant_access();
                controls();
            }
            return TRUE;
        }
        if(embedded && session.peer && session.peer->authenticated && (id==1114||id==1122)) {
            file_tab=id==1122;
            arrange();
            return TRUE;
        }


        if(id==1119 || (id==1118 && session.server && !session.peer)) {
            wchar_t invite[80],label[16];
            rd_id_label(label,device_id);
            if(id==1119)wcscpy(invite,label);
            else swprintf(invite,80,L"%ls / %hs",label,registration.password);
            status(rd_clip_set(root(),invite)?L"Не удалось скопировать данные.":
                   id==1119?L"ID скопирован":L"ID и пароль скопированы. Передайте их личным сообщением.");
            SecureZeroMemory(invite,sizeof(invite));
            return TRUE;
        }
        if(id==1130) {
            HWND owner=l?(HWND)l:root();
            if(session.peer||ticking||outgoing) {
                MessageBoxW(owner,L"Откройте настройки в главном окне вне сеанса.",L"Remote Desktop",MB_ICONINFORMATION);return TRUE;
            }
            ticking=1;
            int changed=rd_policy_dialog(owner);
            ticking=0;
            if(changed>0){retire(1);status(L"Настройки доступа сохранены.");}
            return TRUE;
        }
        if((id==1131||id==1132)&&(outgoing||session.peer||suspended||ticking)){
            MessageBoxW((HWND)l,L"Откройте настройки в главном окне вне сеанса.",L"Remote Desktop",MB_ICONINFORMATION);
            return TRUE;
        }
        if((id==1121||id==1131) && !session.peer && !ticking && *device_id) {
            ticking=1;
            int ok=rd_otp_configure(id==1131?(HWND)l:root(),device_id);
            ticking=0;
            if(ok>0) {
                retire(1);
                status(rd_otp_enabled()==1?L"Двухфакторная аутентификация включена.":
                       L"Двухфакторная аутентификация отключена.");
            } else if(ok<0) status(L"Не удалось открыть настройки защиты.");
            return TRUE;
        }
        if(id==1120 && session.server && !session.peer && !ticking) {
            retire(1);
            status(L"Обновление пароля…");
            return TRUE;
        }
        if((id==1116||id==1132) && !session.peer && !ticking) {
            ticking=1;
            int ok=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(108),id==1132?(HWND)l:root(),network_proc,0)==IDOK;
            ticking=0;
            if(ok) {
                retire(1);
                status(accepting?L"Применение настроек сети…":L"Настройки сети сохранены.");
            }
            return TRUE;
        }
        if(id==1110 && IsWindowEnabled(GetDlgItem(hwnd,id))) {
            if(session.peer && !session.peer->authenticated) {
                if(session.otp_pending==2) {
                    session.owner_confirmed=1;session.otp_pending=1;
                    if(rd_connection_send(session.peer,RD_MSG_TOTP_REQUEST,NULL,0))stop_session(L"Не удалось запросить второй фактор");
                    controls();status(L"Ожидание кода из приложения-аутентификатора.");
                } else grant_access();
            }
            else if(!accepting && device_id[0]) {
                accepting=1;retry_after=0;
                status(L"Подключение…");controls();
            }
            return TRUE;
        }
        if(id==1111) {
            if(session.peer)stop_session(L"Сеанс завершён.");
            else if(!ticking) {
                accepting=0;
                retire(1);controls();
                status(L"Новые запросы не принимаются.");
            }
            return TRUE;
        }
        if ((id>=1105 && id<=1107) || id==1117) {
            SendDlgItemMessageW(panel,1123,CB_SETCURSEL,PROFILE_CUSTOM,0);
            if (!IsDlgButtonChecked(hwnd,1105)) CheckDlgButton(hwnd,1107,BST_UNCHECKED);
            if (session.peer && session.peer->authenticated) grant_access();
            if (id==1107 && IsDlgButtonChecked(hwnd,1107)&&!session.scope.window)
                status(L"ИИ-агенты смогут получать снимки экрана. Действия требуют подтверждения.");
            controls();
            return TRUE;
        }
        if(id==1125 && !session.files_only && session.peer && session.peer->authenticated &&
            (session.access&RD_ACCESS_EXCHANGE) && !ticking) {
            ticking=1;
            release_input();
            rd_print_offer(&session.file,root(),session.peer,status);
            ticking=0;
            return TRUE;
        }
        if(id==1135&&session.peer&&session.peer->authenticated&&(session.access&RD_ACCESS_EXCHANGE)){
            release_input();rd_folder_offer(&session.file,root(),status,NULL);return TRUE;
        }
        if (id>=1112 && id<=1114 && session.peer && session.peer->authenticated) {
            if (id!=1114 && !(session.access & RD_ACCESS_EXCHANGE)) return TRUE;
            if (id==1112 && session.files_only) return TRUE;
            release_input();
            if (id==1113) rd_file_offer(&session.file,root(),session.peer,status);
            else if (rd_exchange_send(root(),session.peer,id==1112 ? RD_MSG_CLIPBOARD : RD_MSG_CHAT))
                status(L"Не удалось отправить данные. Проверьте текст и соединение.");
            return TRUE;
        }
    }
    return FALSE;
}


void rd_share_drop(const wchar_t *path){
    if(session.stopped||!session.peer||!session.peer->authenticated||!(session.access&RD_ACCESS_EXCHANGE)){
        status(L"Передача файлов недоступна.");return;
    }
    release_input();
    rd_file_offer_selected(&session.file,root(),session.peer,status,path);
}
HWND rd_share_create(HWND parent) {
    return CreateDialogParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(105),parent,host_proc,0);
}
int rd_share_has_peer(void){return session.peer!=NULL||ticking;}
int rd_share_can_configure(void){
    return panel&&!outgoing&&!suspended&&!closing&&!rd_share_has_peer();
}
int rd_share_change_requests(unsigned previous,unsigned next) {
    if(next>2||!rd_share_can_configure())return -1;
    /* A password or trusted-device choice may have changed in another
       dialog. Only edit the one field that belongs to this page. */
    rd_policy latest={0};
    int ok=rd_policy_read(&latest)>=0 && latest.requests==previous;
    if(ok){
        latest.requests=next;
        ok=!rd_policy_write(&latest);
    }
    SecureZeroMemory(&latest,sizeof(latest));
    if(ok){retire(1);status(L"Настройки доступа сохранены.");}
    return ok?0:-1;
}
int rd_share_stop(void) {
    closing=1;
    if(ticking && session.server) {
        stop_session(L"Отключение");
        return 1;
    }
    return 0;
}
void rd_share_suspend(int pause) {
    if(!panel || suspended==pause)return;
    suspended=pause;
    if(pause)retire(1);
}
void rd_share_options(int loopback,int only_outgoing) {
    local_only=loopback;
    outgoing=only_outgoing;
}
int rd_share_is_self(const char *id) {
    return !strcmp(id,device_id);
}
int rd_share_run(int loopback,uint16_t port) {
    local_only=loopback;
    rd_read_palette();
    return DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(103),NULL,host_proc,port)<0;
}
