#include "rd_session.h"
#include "rd_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>

static rd_ui *ui;
static rd_transport *transport;
static rd_connection *peer;
static rd_image image;
static unsigned char access;
static unsigned char quality[]={80,20};
static ULONGLONG started, last_ping, last_packet;
static rd_connection_info address;
static HANDLE dialing;
static int cancelled;
static unsigned char pairing[16];
static char room[9];
static unsigned long generation;

static void settings(const rd_ui_config *config,void *ctx) {
    (void)ctx;
    quality[0]=(unsigned char)config->quality;
    quality[1]=(unsigned char)config->fps_limit;
    if (peer && peer->authenticated)
        rd_connection_send(peer,RD_MSG_QUALITY,quality,sizeof(quality));
}

static void remember_address(void) {
    if (!address.remember) return;
    rd_connection_info saved[64];
    int n=rd_ui_get_connections(ui,saved,64);
    for (int i=0;i<n;++i) {
        if (!strcmp(saved[i].host,address.host) && saved[i].port==address.port) return;
    }
    snprintf(address.name,sizeof(address.name),"%.108s:%u",address.host,address.port);
    snprintf(address.id,sizeof(address.id),"%.55s:%u",address.host,address.port);
    rd_ui_add_connection(ui,&address);
}

static int receive_message(rd_connection *c,const rd_message_header *h,const void *data,void *ctx) {
    (void)ctx;
    const unsigned char *p=data;
    last_packet=GetTickCount64();
    if (h->type==RD_MSG_HELLO) return c->authenticated || h->payload_size ? -1 : 0;
    if (h->type==RD_MSG_ACCESS) {
        if (h->payload_size!=1 || !(p[0] & RD_ACCESS_VIEW) || p[0]>15) return -1;
        if (!c->authenticated) {
            c->authenticated=1;
            remember_address();
            rd_ui_set_state(ui,RD_UI_STATE_CONNECTED,"Подключено");
            if (rd_connection_send(c,RD_MSG_QUALITY,quality,sizeof(quality))) return -1;
        }
        access=p[0];
        rd_ui_set_access(ui,access);
        return 0;
    }
    if (!c->authenticated) return -1;

    switch (h->type) {
    case RD_MSG_SCREEN_FRAME: {
        rd_frame_info info;
        if (rd_frame_decode(&image,data,h->payload_size,&info)) return -1;
        rd_ui_update_frame(ui,&info,image.pixels);
        uint32_t seq=htonl(info.frame_number);
        return rd_connection_send(c,RD_MSG_ACK,&seq,sizeof(seq));
    }
    case RD_MSG_CHAT:
    case RD_MSG_FILE_TRANSFER:
    case RD_MSG_CLIPBOARD:
        if (h->type!=RD_MSG_CHAT && !(access & RD_ACCESS_EXCHANGE)) return -1;
        if (rd_exchange_receive(rd_ui_get_window(ui),h->type,data,h->payload_size)<0)
            rd_ui_status(ui,L"Ошибка приёма. Выберите новое имя файла.");
        last_packet=GetTickCount64();
        return 0;
    case RD_MSG_PONG: {
        uint64_t stamp;
        if (h->payload_size!=sizeof(stamp)) return -1;
        memcpy(&stamp,data,sizeof(stamp));
        rd_ui_ping(ui,(unsigned)(last_packet-stamp));
        return 0;
    }
    default:
        return -1;
    }
}

static void finish(const char *text) {
    if (transport) rd_transport_destroy(transport);
    transport=NULL;
    peer=NULL;
    ++generation;
    access=0;
    rd_image_free(&image);
    SecureZeroMemory(pairing,sizeof(pairing));
    if (text) rd_ui_set_state(ui,RD_UI_STATE_DISCONNECTED,text);
}

static unsigned __stdcall dial(void *unused) {
    (void)unused;
    rd_transport_config cfg;
    rd_transport_config_default(&cfg);
    cfg.bind_address=address.host;
    cfg.port=address.port;
    cfg.pairing_key=pairing;
    cfg.relay_room=room[0]?room:NULL;
    cfg.on_message=receive_message;
    transport=rd_transport_create(&cfg);
    if (transport && !rd_transport_start(transport,NULL))
        peer=rd_transport_get_connection(transport);
    return 0;
}

static void start_connect(const char *host,uint16_t port,const rd_connection_info *info,void *ctx) {
    (void)ctx;
    if (dialing || peer || !info || !host || !port || rd_invitation_parse(info->code,room,pairing)) return;
    address=*info;
    SecureZeroMemory(address.code,sizeof(address.code));
    cancelled=0;
    rd_ui_set_state(ui,RD_UI_STATE_CONNECTING,"Установка защищённого соединения…");
    dialing=(HANDLE)_beginthreadex(NULL,0,dial,NULL,0,NULL);
    if (!dialing) finish("Не удалось начать подключение");
}

static void disconnect(void *ctx) {
    (void)ctx;
    if (dialing) {
        cancelled=1;
        rd_ui_status(ui,L"Отмена подключения…");
        return;
    }
    if (peer) rd_connection_send(peer,RD_MSG_DISCONNECT,NULL,0);
    finish("Отключено");
}

static void input(const rd_input_event *e,void *ctx) {
    (void)ctx;
    if (dialing || !peer || !peer->authenticated || !(access & RD_ACCESS_CONTROL)) return;
    uint8_t bytes[RD_INPUT_SIZE];
    rd_input_pack(bytes,e);
    rd_connection_send(peer,RD_MSG_INPUT,bytes,sizeof(bytes));
}

static void action(int id,void *ctx) {
    (void)ctx;
    if (dialing || !peer || !peer->authenticated) return;
    if (id==RD_UI_RELEASE) {
        rd_connection_send(peer,RD_MSG_RELEASE,NULL,0);
        return;
    }
    rd_message_type type;
    if (id==RD_UI_BTN_CHAT) type=RD_MSG_CHAT;
    else if (!(access & RD_ACCESS_EXCHANGE)) return;
    else if (id==RD_UI_BTN_CLIPBOARD) type=RD_MSG_CLIPBOARD;
    else if (id==RD_UI_BTN_FILE_XFER) type=RD_MSG_FILE_TRANSFER;
    else return;
    if (rd_exchange_send(rd_ui_get_window(ui),peer,type))
        rd_ui_status(ui,L"Не отправлено. Проверьте текст или размер файла (до 8 МиБ).");
    last_packet=GetTickCount64();
}

static void tick(void *ctx) {
    (void)ctx;
    ULONGLONG now=GetTickCount64();
    if (dialing) {
        if (WaitForSingleObject(dialing,0)!=WAIT_OBJECT_0) return;
        CloseHandle(dialing);
        dialing=NULL;
        SecureZeroMemory(pairing,sizeof(pairing));
        if (cancelled || !peer) {
            finish(cancelled ? "Подключение отменено" : "Проверьте адрес, порт и код подключения");
            return;
        }
        started=last_ping=last_packet=now;
        rd_ui_set_state(ui,RD_UI_STATE_AUTHENTICATING,"Ожидание разрешения владельца");
    }
    if (!peer) return;
    if ((!peer->authenticated && now-started>65000) || now-last_packet>120000) {
        finish("Время ожидания истекло");
        return;
    }
    /* A single frame spans multiple TLS records. Limit work per UI tick. */
    for (int i=0;i<96 && GetTickCount64()-now<14;++i) {
        int rc=rd_connection_poll(peer,0);
        if (rc<0) {
            finish(peer->authenticated ? "Сеанс завершён" : "Подключение отклонено или прервано");
            return;
        }
        if (!rc) break;
    }
    if (peer->authenticated && now-last_ping>2500) {
        last_ping=now;
        rd_connection_send(peer,RD_MSG_PING,&now,sizeof(now));
    }
}

int main(int argc,char **argv) {
    const char *host=NULL;
    uint16_t port=21117;
    for (int i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--host") && i+1<argc) host=argv[++i];
        else if (!strcmp(argv[i],"--port") && i+1<argc) {
            if (rd_pair_port(argv[++i],&port)) return 2;
        } else {
            puts("rd-client [--host HOST] [--port N]");
            return strcmp(argv[i],"--help") ? 2 : 0;
        }
    }
    DWORD pid;
    if (GetConsoleProcessList(&pid,1)==1) FreeConsole();
    rd_ui_config cfg;
    rd_ui_config_default(&cfg);
    cfg.width=1120;
    cfg.height=700;
    rd_ui_callbacks callbacks={.on_connect=start_connect,.on_disconnect=disconnect,
        .on_action=action,.on_input=input,.on_settings_changed=settings,.on_tick=tick};
    ui=rd_ui_create(&cfg,&callbacks);
    if (!ui) return 1;
    rd_ui_connect_prompt(ui,host,port);
    int rc=rd_ui_run(ui);
    if (dialing) {
        WaitForSingleObject(dialing,INFINITE);
        CloseHandle(dialing);
    }
    finish(NULL);
    rd_ui_destroy(ui);
    return rc;
}
