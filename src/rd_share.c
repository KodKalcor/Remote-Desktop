#include "rd_session.h"
#include "rd_codex.h"
#include "rd_audio.h"
#include "rd_design.h"
#include <iphlpapi.h>
#include <bcrypt.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define DEFAULT_PORT 21117
#define INVITE_LIFETIME 300000
#define CONSENT_TIMEOUT 60000

static HWND panel;
static int local_only;
static int closing;
static rd_monitor_info monitors[16];
static int monitor_count;

typedef struct sharing {
    rd_transport *server;
    rd_connection *peer;
    rd_input_injector *input;
    rd_screen_capture *capture;
    rd_monitor_info monitor;
    unsigned char key[16], access;
    unsigned char held[256], buttons[3];
    ULONGLONG started, last_seen, last_frame, last_display_check;
    uint32_t seq, waiting_ack;
    int quality, fps, stopped, files_only;
    int width, height;
    rd_call approved;
    uint32_t ticket;
    ULONGLONG approved_until;
    HWND approved_target;
    uint8_t *pixels, *scaled, *previous;
    size_t pixel_cap, scaled_cap, prev_cap, prev_len;
    rd_image jpeg;
    rd_transfer file;
    rd_sound *audio;
} sharing;
static sharing session;


static int embedded;
static HWND root(void) { return GetAncestor(panel,GA_ROOT); }
static void arrange(void) {
    RECT rc;
    GetClientRect(panel,&rc);
    int w=rd_units(panel,rc.right),h=rd_units(panel,rc.bottom);
    int left=22, span=w-44,half=(span-8)/2;
    int active=session.server!=NULL,paired=session.peer&&session.peer->authenticated;
    int request=session.peer&&!paired;
    int compact=h<536;
    int offset=compact?-15:0;
    rd_place(panel,1101,left,83+offset,span-83,185);
    rd_place(panel,1102,w-83,86+offset,53,22);
    rd_place(panel,1110,left,212+offset,active?half:span,38);
    rd_place(panel,1118,left,212+offset,half,38);
    rd_place(panel,1111,left+half+8,212+offset,span-half-8,38);
    ShowWindow(GetDlgItem(panel,1110),!active||request?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(panel,1118),active&&!session.peer?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(panel,1111),active?SW_SHOW:SW_HIDE);
    rd_place(panel,1103,left,288+offset,span,185);
    rd_place(panel,1116,left,321+offset,span,26);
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
    int relay=IsDlgButtonChecked(panel,1116)==BST_CHECKED;
    rd_box(&p,0,0,w+2,p.h+2,0,SIDE,SIDE);
    rd_box(&p,w-1,0,1,p.h,0,LINE,LINE);
    rd_label(&p,22,17+y/2,span-28,32,L"Ваш компьютер",21,600,INK,0);
    rd_glyph(&p,w-44,24+y/2,19,0xe7f4,BRAND);
    rd_label(&p,22,56+y,span-75,21,relay?L"Адрес ретранслятора":L"Ваш адрес",14,600,MUTED,0);
    rd_label(&p,w-94,56+y,74,21,L"Порт",14,600,MUTED,0);
    rd_field(&p,1102,w-94,81+y,72,31);
    rd_label(&p,22,125+y,span,22,session.peer?L"Состояние сеанса":L"Одноразовый код",14,600,MUTED,0);
    wchar_t text[64]={0};
    GetDlgItemTextW(panel,1104,text,64);
    if (session.peer) {
        int ok=session.peer->authenticated;
        rd_box(&p,22,156+y,span,42,7,SOFT,SOFT);
        rd_glyph(&p,34,168+y,18,ok?0xe73e:0xe823,ok?GREEN:BRAND);
        rd_label(&p,63,156+y,span-48,42,session.files_only?L"Передача файлов":
                 ok?L"Идёт показ экрана":L"Входящий запрос",16,600,INK,0);
    } else if (*text) {
        size_t len=wcslen(text);
        int split=len>37?27:17;
        if (len>=(size_t)split) {
            rd_label(&p,22,175+y,span,23,text+split,16,600,BRAND,0);
            text[split]=0;
        }
        rd_label(&p,22,152+y,span,23,text,16,600,BRAND,0);
    } else {
        rd_label(&p,22,151+y,span,44,L"Получите код и передайте его тому, кто будет подключаться.",14,400,MUTED,DT_WORDBREAK);
    }
    SecureZeroMemory(text,sizeof(text));
    rd_label(&p,22,261+y,span,21,L"Экран для показа",14,600,MUTED,0);
    rd_box(&p,22,354+y,span,1,0,LINE,LINE);
    rd_label(&p,22,362+y,span,25,L"Разрешения",16,600,INK,0);
    rd_end(&p);
}
static void style_share(void) {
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
    rd_textfont(GetDlgItem(panel,1101),17,600);
    rd_textfont(GetDlgItem(panel,1103),15,400);
    rd_edit(GetDlgItem(panel,1102),NULL,5);
    rd_textfont(GetDlgItem(panel,1108),13,400);
    rd_textfont(GetDlgItem(panel,1115),13,400);
    rd_style(GetDlgItem(panel,1110),RD_PRIMARY,0xe710,SIDE);
    rd_style(GetDlgItem(panel,1118),RD_PRIMARY,0xe8c8,SIDE);
    rd_style(GetDlgItem(panel,1111),RD_DANGER,0,SIDE);
    rd_style(GetDlgItem(panel,1112),RD_SECONDARY,0xe77f,SIDE);
    rd_style(GetDlgItem(panel,1113),RD_SECONDARY,0xe8a5,SIDE);
    rd_style(GetDlgItem(panel,1114),RD_SECONDARY,0xe8bd,SIDE);
    int ids[]={1105,1106,1107,1116,1117};
    for(size_t i=0;i<ARRAYSIZE(ids);i++) rd_style(GetDlgItem(panel,ids[i]),RD_PLAIN,0,SIDE);
}

static void status(const wchar_t *s) {
    SetDlgItemTextW(panel,1108,s);
}

static void enable(int id, int yes) {
    EnableWindow(GetDlgItem(panel,id),yes);
}

static void controls(void) {
    int active = session.server != NULL;
    if (embedded) SendMessageW(root(),RD_SHARING,active,0);
    arrange();
    int paired = session.peer && session.peer->authenticated;
    for (int id=1101; id<=1103; ++id) enable(id,!active);
    enable(1116,!active);
    enable(1107,!session.files_only && IsDlgButtonChecked(panel,1105)==BST_CHECKED);
    enable(1105,!session.files_only);
    enable(1106,!session.files_only);
    enable(1117,!session.files_only);
    enable(1110,!active || (session.peer && !paired));
    enable(1111,active);
    enable(1112,paired && !session.files_only && (session.access & RD_ACCESS_EXCHANGE));
    enable(1113,paired && (session.access & RD_ACCESS_EXCHANGE));
    enable(1114,paired);
    SetDlgItemTextW(panel,1110,paired ? L"Подключено" : session.peer ? L"Разрешить" :
                    active ? L"Ожидание" : L"Создать код");
    rd_style(GetDlgItem(panel,1110),RD_PRIMARY,active?0xe73e:0xe710,SIDE);
    SetDlgItemTextW(panel,1111,session.peer && !paired ? L"Отклонить" : L"Отключить");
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
    release_input();
    if (session.server) rd_transport_stop(session.server);
    status(reason);
}

static void grant_access(void) {
    if (!session.peer || session.stopped) return;
    unsigned char mode = RD_ACCESS_VIEW;
    if (IsDlgButtonChecked(panel,1105)==BST_CHECKED && session.input) {
        mode |= RD_ACCESS_CONTROL;
        if (IsDlgButtonChecked(panel,1107)==BST_CHECKED) mode |= RD_ACCESS_AI;
    } else release_input();
    if (IsDlgButtonChecked(panel,1106)==BST_CHECKED) mode |= RD_ACCESS_EXCHANGE;
    if (IsDlgButtonChecked(panel,1117)==BST_CHECKED) mode |= RD_ACCESS_SOUND;
    else rd_sound_close(&session.audio);
    if (session.files_only) mode=RD_ACCESS_EXCHANGE|RD_ACCESS_FILES_ONLY;
    session.access = mode;
    if (!(mode & RD_ACCESS_EXCHANGE)) rd_file_close(&session.file);
    if (!(mode & RD_ACCESS_AI)) {
        session.approved_until=0;
        SecureZeroMemory(&session.approved,sizeof(session.approved));
    }
    session.peer->authenticated = 1;
    session.last_seen = GetTickCount64();
    if (rd_connection_send(session.peer,RD_MSG_ACCESS,&mode,1)) {
        stop_session(L"Соединение прервано.");
        return;
    }
    status(session.files_only?L"Доступны файлы и чат. Экран не передаётся." :
           mode & RD_ACCESS_AI ? L"Codex может получать снимки экрана. Каждое действие требует вашего подтверждения."
           : mode & RD_ACCESS_CONTROL ? L"Экран виден участнику. Доступны мышь и клавиатура."
                                    : L"Идёт показ экрана. Управление отключено.");
    controls();
}

static void connected(rd_connection *c, void *ctx) {
    (void)ctx;
    session.peer = c;
    session.last_seen = GetTickCount64();
    SetDlgItemTextW(panel,1104,L"Код использован");
    wchar_t text[196];
    swprintf(text,196,L"Запрос от %hs. Разрешить показ выбранного экрана?",c->peer_addr);
    status(text);
    controls();
    if (IsIconic(root())) ShowWindow(root(),SW_RESTORE);
    SetForegroundWindow(root());
    SetFocus(GetDlgItem(panel,1111));
    FlashWindow(root(),TRUE);
}

static void disconnected(rd_connection *c, void *ctx) {
    (void)ctx;
    if (session.peer == c) {
        session.peer = NULL;
        stop_session(L"Участник отключился. Для нового сеанса создайте код.");
    }
}

static int apply_input(rd_input_event *e) {
    if (!(session.access & RD_ACCESS_CONTROL) || !session.input) return -1;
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

static int message(rd_connection *c,const rd_message_header *h,const void *data,void *ctx) {
    (void)ctx;
    if (session.stopped || session.peer!=c) return -1;
    if (h->type==RD_MSG_DISCONNECT) return -1;
    if (!c->authenticated && !session.files_only && h->type==RD_MSG_FILE_SESSION && !h->payload_size) {
        session.files_only=1;
        for(int id=1105;id<=1107;id++) CheckDlgButton(panel,id,BST_UNCHECKED);
        CheckDlgButton(panel,1117,BST_UNCHECKED);
        controls();
        wchar_t request[190];
        swprintf(request,190,L"Запрос от %hs. Разрешить обмен файлами и сообщениями без показа экрана?",c->peer_addr);
        status(request);
        return 0;
    }
    if (!c->authenticated) return -1;
    if(session.files_only && h->type!=RD_MSG_FILE_TRANSFER && h->type!=RD_MSG_FILE_DATA &&
        h->type!=RD_MSG_FILE_STATE && h->type!=RD_MSG_PING && h->type!=RD_MSG_CHAT) return -1;
    session.last_seen = GetTickCount64();
    const uint8_t *p = data;
    switch (h->type) {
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
        if (h->payload_size<=4) return -1;
        uint8_t reply[5]={0};
        memcpy(reply,data,4);
        session.approved_until=0;
        rd_call call;
        if ((session.access & RD_ACCESS_AI) && session.width && session.height &&
            !rd_parse_call(p+4,h->payload_size-4,session.width,session.height,&call) &&
            call.tool>RD_SCREENSHOT) {
            release_input();
            if (rd_call_confirm(root(),&call) && !session.stopped && (session.access & RD_ACCESS_AI)) {
                session.approved=call;
                memcpy(&session.ticket,p,4);
                session.approved_target=GetForegroundWindow();
                session.approved_until=GetTickCount64()+3500;
                return rd_connection_send(c,RD_MSG_AI_CONFIRM,reply,5);
            }
            status(L"Запрос Codex отклонён.");
        }
        return rd_connection_send(c,RD_MSG_AI_RESPONSE,reply,5);
    }
    case RD_MSG_AI_COMMIT: {
        if (h->payload_size!=5) return -1;
        uint8_t reply[5]={0};
        memcpy(reply,p,4);
        if (session.approved_until && !memcmp(&session.ticket,p,4)) {
            int current=session.approved_until>=GetTickCount64() &&
                session.approved_target==GetForegroundWindow();
            session.approved_until=0;
            if (current && p[4]==1 && (session.access & RD_ACCESS_AI)) {
                release_input();
                reply[4]=!rd_call_execute(&session.approved,session.input,session.width,session.height,apply_input);
                release_input();
                session.prev_len=0;
            }
            wchar_t action[140];
            swprintf(action,140,L"Codex · %hs · %ls",rd_tool_name(session.approved.tool),
                     reply[4] ? L"выполнено" : L"отменено");
            status(action);
            SecureZeroMemory(&session.approved,sizeof(session.approved));
        }
        return rd_connection_send(c,RD_MSG_AI_RESPONSE,reply,5);
    }
    case RD_MSG_INPUT: {
        rd_input_event e;
        if (rd_input_unpack(data,h->payload_size,&e)) return -1;
        apply_input(&e);
        return 0;
    }
    case RD_MSG_RELEASE:
        release_input();
        return 0;
    case RD_MSG_QUALITY:
        if (h->payload_size!=2 || p[0]<20 || p[0]>95 || !p[1] || p[1]>30) return -1;
        session.quality=p[0];
        session.fps=p[1];
        session.prev_len=0;
        return 0;
    case RD_MSG_ACK: {
        uint32_t seq;
        if (h->payload_size!=sizeof(seq)) return -1;
        memcpy(&seq,data,sizeof(seq));
        if (ntohl(seq)==session.seq) session.waiting_ack=0;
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

/* Nearest-neighbour downscale for tightly packed BGRA32 frames. */
static void host_scale_bgra(const uint8_t *src, uint32_t sw, uint32_t sh,
                            uint8_t *dst, uint32_t dw, uint32_t dh) {
    for (uint32_t y = 0; y < dh; y++) {
        uint32_t sy = (uint32_t)((uint64_t)y * sh / dh);
        const uint32_t *srow = (const uint32_t *)(src + (size_t)sy * sw * 4);
        uint32_t *drow = (uint32_t *)(dst + (size_t)y * dw * 4);
        for (uint32_t x = 0; x < dw; x++) {
            uint32_t sx = (uint32_t)((uint64_t)x * sw / dw);
            drow[x] = srow[sx];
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

static void host_on_tick(void *ctx) {
    (void)ctx;
    MSG msg;
    for (int i=0;i<64 && PeekMessageW(&msg,NULL,0,0,PM_REMOVE);++i) {
        if (msg.message==WM_QUIT) {
            closing=1;
            stop_session(L"Закрытие");
            return;
        }
        if (!rd_chat_route(&msg) && !IsDialogMessageW(root(),&msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (session.stopped) return;
    ULONGLONG now=GetTickCount64();
    if (session.approved_until && session.approved_until<now) {
        session.approved_until=0;
        SecureZeroMemory(&session.approved,sizeof(session.approved));
    }
    if (!session.peer || !session.peer->authenticated) {
        if (now-session.started > INVITE_LIFETIME ||
            (session.peer && now-session.last_seen>CONSENT_TIMEOUT))
            stop_session(L"Время ожидания истекло. Создайте новый код.");
        return;
    }
    if (now-session.last_seen>120000) {
        stop_session(L"Нет ответа от участника.");
        return;
    }
    if(session.files_only) return;
    if (rd_sound_send(session.audio,session.peer)) {
        CheckDlgButton(panel,1117,BST_UNCHECKED);
        grant_access();
        status(L"Передача звука остановлена.");
    }
    if (session.waiting_ack || now-session.last_frame < (unsigned)(1000/session.fps)) return;
    if (now-session.last_display_check>1000) {
        session.last_display_check=now;
        if (!same_monitor()) {
            stop_session(L"Изменились параметры экрана. Выберите монитор заново.");
            return;
        }
    }
    session.last_frame=now;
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
    if (session.prev_len==bytes && !memcmp(frame,session.previous,bytes)) return;
    if (host_ensure_buffer(&session.previous,&session.prev_cap,bytes)) goto fail;
    memcpy(session.previous,frame,bytes);
    session.prev_len=bytes;
    size_t n;
    if (rd_frame_encode(&session.jpeg,frame,w,h,session.quality,++session.seq,now*1000,&n)) goto fail;
    if (rd_connection_send(session.peer,RD_MSG_SCREEN_FRAME,session.jpeg.pixels,(uint32_t)n)) {
        stop_session(L"Соединение прервано.");
        return;
    }
    session.waiting_ack=1;
    session.width=(int)w;
    session.height=(int)h;
    return;
fail:
    stop_session(L"Не удалось подготовить кадр.");
}

static void list_monitors(void) {
    HWND box=GetDlgItem(panel,1103);
    SendMessageW(box,CB_RESETCONTENT,0,0);
    monitor_count=rd_screen_get_monitors(monitors,16);
    int primary=0;
    for (int i=0;i<monitor_count;++i) {
        wchar_t label[64];
        swprintf(label,64,L"%d   ·   %d × %d",i+1,monitors[i].width,monitors[i].height);
        SendMessageW(box,CB_ADDSTRING,0,(LPARAM)label);
        if (monitors[i].is_primary) primary=i;
    }
    SendMessageW(box,CB_SETCURSEL,primary,0);
}

static void share(void) {
    int index=(int)SendDlgItemMessageW(panel,1103,CB_GETCURSEL,0,0);
    char port_text[16];
    uint16_t port;
    GetDlgItemTextA(panel,1102,port_text,sizeof(port_text));
    if (rd_pair_port(port_text,&port) || index<0 || index>=monitor_count) {
        status(L"Проверьте порт и выбранный монитор.");
        return;
    }
    session=(sharing){.fps=20,.quality=80,.monitor=monitors[index]};
    char code[RD_CODE_SIZE], invite[64], relay_host[256], room[9];
    if (rd_pair_new(session.key,code)) { status(L"Ошибка генерации кода."); return; }
    rd_transport_config cfg={0};
    rd_transport_config_default(&cfg);
    cfg.port=port;
    if (IsDlgButtonChecked(panel,1116)) {
        unsigned int r;
        if (BCryptGenRandom(NULL,(PUCHAR)&r,sizeof(r),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0)
            goto done;
        snprintf(room,sizeof(room),"%08X",r);
        GetDlgItemTextA(panel,1101,relay_host,sizeof(relay_host));
        if (!relay_host[0]) { status(L"Введите адрес ретранслятора."); goto done; }
        cfg.bind_address=relay_host;
        cfg.relay_room=room;
        snprintf(invite,sizeof(invite),"R%s-%s",room,code);
    } else snprintf(invite,sizeof(invite),"%s",code);
    if (!cfg.relay_room) {
        struct in_addr address;
        GetDlgItemTextA(panel,1101,relay_host,sizeof(relay_host));
        if (inet_pton(AF_INET,relay_host,&address)!=1 || address.s_addr==INADDR_ANY) {
            status(L"Выберите локальный IPv4-адрес.");
            goto done;
        }
        cfg.bind_address=relay_host;
    }
    if (local_only) cfg.bind_address="127.0.0.1";
    cfg.pairing_key=session.key;
    cfg.single_peer=1;
    cfg.is_server=1;
    cfg.on_connect=connected;
    cfg.on_disconnect=disconnected;
    cfg.on_message=message;
    cfg.on_tick=host_on_tick;
    session.server=rd_transport_create(&cfg);
    if (!session.server) {
        status(cfg.relay_room ? L"Не удалось подключиться к ретранслятору." : L"Не удалось открыть порт. Выберите другой.");
        goto done;
    }
    rd_screen_config capture={.monitor_index=index, .preferred_backend=RD_SCREEN_GDI,
                              .output_format=RD_FRAME_BGRA32, .capture_cursor=1};
    session.capture=rd_screen_create(&capture);
    session.input=rd_input_create(NULL);
    if (!session.capture || !session.input || !same_monitor() ||
        host_ensure_buffer(&session.pixels,&session.pixel_cap,
                           (size_t)session.monitor.width*session.monitor.height*4)) {
        status(L"Проверьте доступ к выбранному монитору.");
        goto done;
    }
    SetDlgItemTextA(panel,1104,invite);
    SetDlgItemTextW(panel,1115,RegisterHotKey(panel,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F12)?
        L"Ctrl + Alt + F12     Завершить показ":L"Для отключения закройте это окно.");
    controls();
    status(L"Передайте адрес, порт и код участнику. Код действует 5 минут.");
    session.started=GetTickCount64();
    rd_transport_start(session.server,NULL);
    if (!session.stopped) status(L"Канал закрыт. Создайте новый код.");
done:
    rd_chat_close();
    UnregisterHotKey(panel,1);
    rd_sound_close(&session.audio);
    rd_file_close(&session.file);
    release_input();
    rd_transport_destroy(session.server);
    rd_screen_destroy(session.capture);
    rd_input_destroy(session.input);
    free(session.pixels);
    free(session.scaled);
    free(session.previous);
    rd_image_free(&session.jpeg);
    SecureZeroMemory(&session,sizeof(session));
    SecureZeroMemory(code,sizeof(code));
    SecureZeroMemory(invite,sizeof(invite));
    SetDlgItemTextW(panel,1104,L"");
    for (int i=1105;i<=1107;++i) CheckDlgButton(panel,i,BST_UNCHECKED);
    CheckDlgButton(panel,1117,BST_UNCHECKED);
    list_monitors();
    controls();
    if (closing) {
        if (embedded) PostMessageW(root(),WM_CLOSE,0,0);
        else EndDialog(panel,0);
    }
}

static void addresses(HWND box) {
    ULONG bytes=0;
    GetAdaptersAddresses(AF_INET,0,NULL,NULL,&bytes);
    IP_ADAPTER_ADDRESSES *all=malloc(bytes);
    if (!local_only && all && GetAdaptersAddresses(AF_INET,0,NULL,all,&bytes)==NO_ERROR) {
        for (IP_ADAPTER_ADDRESSES *a=all; a; a=a->Next) {
            if (a->OperStatus!=IfOperStatusUp || a->IfType==IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (IP_ADAPTER_UNICAST_ADDRESS *u=a->FirstUnicastAddress; u; u=u->Next) {
                struct sockaddr_in *v=(struct sockaddr_in*)u->Address.lpSockaddr;
                char ip[INET_ADDRSTRLEN];
                if (v && v->sin_family==AF_INET && inet_ntop(AF_INET,&v->sin_addr,ip,sizeof(ip)))
                    SendMessageA(box,CB_ADDSTRING,0,(LPARAM)ip);
            }
        }
    }
    free(all);
    SendMessageW(box,CB_ADDSTRING,0,(LPARAM)L"127.0.0.1");
    SendMessageW(box,CB_SETCURSEL,0,0);
}

static INT_PTR CALLBACK host_proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        panel=hwnd;
        embedded=!!(GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_CHILD);
        style_share();
        addresses(GetDlgItem(hwnd,1101));
        SetDlgItemInt(hwnd,1102,(UINT)l,FALSE);
        SendDlgItemMessageW(hwnd,1102,EM_SETLIMITTEXT,5,0);
        list_monitors();
        controls();
        return TRUE;
    }
    if (msg==WM_DESTROY) { UnregisterHotKey(hwnd,1); panel=NULL; return FALSE; }
    if (msg==WM_PAINT) { paint_share();return TRUE; }
    if (msg==WM_SIZE && panel && GetDlgItem(hwnd,1101)) arrange();
    if (msg==WM_ERASEBKGND) return TRUE;
    INT_PTR color=rd_colors(msg,w,l,SIDE);
    if (color) return color;
    if (msg==WM_HOTKEY && session.server) { stop_session(L"Сеанс остановлен."); return TRUE; }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        if (embedded) { if(session.server) stop_session(L"Показ завершён.");return TRUE; }
        closing=1;
        if (session.server) stop_session(L"Отключение");
        else EndDialog(hwnd,0);
        return TRUE;
    }
    if (msg==WM_COMMAND) {
        int id=LOWORD(w);
        if (id==1118 && session.server && !session.peer) {
            wchar_t address[256],port[10],code[64],invite[350];
            GetDlgItemTextW(hwnd,1101,address,256);
            GetDlgItemTextW(hwnd,1102,port,10);
            GetDlgItemTextW(hwnd,1104,code,64);
            swprintf(invite,350,L"%ls:%ls %ls",address,port,code);
            status(rd_clip_set(root(),invite) ? L"Не удалось скопировать приглашение." :
                   L"Адрес и код скопированы. Отправьте их личным сообщением.");
            SecureZeroMemory(code,sizeof(code));
            SecureZeroMemory(invite,sizeof(invite));
            return TRUE;
        }
        if (id==1116 && !session.server) {
            InvalidateRect(hwnd,NULL,FALSE);
            int relay=IsDlgButtonChecked(hwnd,1116);
            SetDlgItemInt(hwnd,1102,relay ? 21118 : DEFAULT_PORT,FALSE);
            if (relay) SetDlgItemTextW(hwnd,1101,L"");
            else SendDlgItemMessageW(hwnd,1101,CB_SETCURSEL,0,0);
            status(relay ? L"Введите адрес вашего ретранслятора и его порт." :
                           L"Прямое соединение. Выберите адрес для передачи участнику.");
            return TRUE;
        }
        if (id==1110 && IsWindowEnabled(GetDlgItem(hwnd,id))) {
            if (!session.server) share();
            else if (session.peer && !session.peer->authenticated) grant_access();
            return TRUE;
        }
        if (id==1111 && session.server) { stop_session(L"Показ завершён."); return TRUE; }
        if ((id>=1105 && id<=1107) || id==1117) {
            if (!IsDlgButtonChecked(hwnd,1105)) CheckDlgButton(hwnd,1107,BST_UNCHECKED);
            if (session.peer && session.peer->authenticated) grant_access();
            if (id==1107 && IsDlgButtonChecked(hwnd,1107))
                status(L"Codex сможет получать снимки экрана. Действия требуют подтверждения.");
            controls();
            return TRUE;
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


HWND rd_share_create(HWND parent) {
    return CreateDialogParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(105),parent,host_proc,DEFAULT_PORT);
}
int rd_share_stop(void) {
    if (!session.server) return 0;
    closing=1;
    stop_session(L"Отключение");
    return 1;
}
int rd_share_run(int loopback,uint16_t port) {
    local_only=loopback;
    return DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(103),NULL,host_proc,port)<0;
}
