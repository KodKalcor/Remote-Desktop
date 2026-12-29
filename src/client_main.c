#include "rd_session.h"
#include "rd_video.h"
#include "rd_direct.h"
#include "rd_board.h"
#include "rd_identity.h"
#include "rd_pair.h"
#include "rd_background.h"
#include "rd_updates.h"
#include "rd_book.h"
#include "rd_audit.h"
#include "rd_devices.h"
#include "rd_otp.h"
#include "rd_design.h"
#include "rd_agent.h"
#include "rd_audio.h"
#include "rd_record.h"
#include <commdlg.h>
#include "rd_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>
#include <time.h>

static rd_ui *ui;
static rd_transport *transport;
static rd_connection *peer;
static rd_image image;
static unsigned char access;
static int otp_requested;
static rd_displays displays;
static int switching;
static unsigned char quality[]={80,20};
static ULONGLONG started, last_ping, last_packet;
static rd_connection_info address;
static rd_connection_info pending_login;
static int awaiting_switch,switch_ready,retry_lookup;
static HANDLE dialing;
static int cancelled;
static unsigned char pairing[16];
static char room[9],resolved[16],password[193];
static rd_network network;
static int loopback;
static rd_direct *direct;
static int direct_wanted,direct_allowed,remote_closed,reconnect_allowed,retries;
static uint32_t last_frame;
static ULONGLONG retry_at;
static const char *dial_error;
static rd_bridge bridge;
static int frame_width,frame_height;
static uint8_t *snapshot;
static size_t snapshot_size;
static int agent_limited;
static rd_transfer file;
static rd_sound *audio;
static int session_volume=100;
static uint8_t want_audio;
static rd_record *recording;
static int automatic_out,per_device,record_attempted;
static unsigned char default_quality[2]={80,20};
static rd_video *decoder;
static int codec_choice,decoder_mask=-1;
static unsigned bad_formats;
static int send_format(rd_connection *c) {
    if(!rd_windows_peer(c)||address.files_only)return 0;
    if(decoder_mask<0)decoder_mask=(int)rd_video_supported();
    static const unsigned modes[]={RD_FRAME_FLAG_AVC|RD_FRAME_FLAG_HEVC,RD_FRAME_FLAG_AVC,RD_FRAME_FLAG_HEVC,0};
    unsigned char mask=(unsigned char)(modes[codec_choice]&decoder_mask&~bad_formats);
    if(bridge.pipe||recording||automatic_out)mask=0;
    SetPropW(rd_ui_get_window(ui),L"RD.VideoChoice",(HANDLE)(UINT_PTR)(codec_choice+1));
    return rd_connection_send(c,RD_MSG_VIDEO_FORMAT,&mask,1);
}
static int send_quality(rd_connection *c) {
    unsigned char q[]={quality[0],(unsigned char)min(quality[1],rd_fast_peer(c)?60:30)};
    return send_format(c)||rd_connection_send(c,RD_MSG_QUALITY,q,sizeof(q));
}
static void profile_quality(int save) {
    wchar_t path[MAX_PATH],id[24],values[32];
    if(!per_device||strlen(address.id)!=9||rd_profile_path(path,L"displays.ini"))return;
    swprintf(id,24,L"ID-%hs",address.id);
    if(save) {
        swprintf(values,32,L"%u",quality[0]*100+quality[1]);
        WritePrivateProfileStringW(id,L"quality",values,path);
    } else {
        unsigned n=GetPrivateProfileIntW(id,L"quality",0,path);
        if(n/100>=20&&n/100<=95&&n%100>=1&&n%100<=60){quality[0]=n/100;quality[1]=n%100;}
    }
}
static void report(const wchar_t *text) { rd_ui_status(ui,text); }

static void end_recording(const wchar_t *reason) {
    if(!recording)return;
    int failed=rd_record_finish(&recording);
    rd_ui_recording(ui,0);
    report(failed?L"Запись прервана. Проверьте размер файла и место на диске.":reason);
}
static void toggle_recording(void) {
    if(recording) {end_recording(L"Видеозапись сохранена");send_format(peer);return;}
    if(!frame_width||!frame_height){report(L"Дождитесь первого кадра");return;}
    wchar_t path[MAX_PATH]=L"Remote Desktop.avi";
    OPENFILENAMEW dialog={.lStructSize=sizeof(dialog),.hwndOwner=rd_ui_get_window(ui),
        .lpstrTitle=L"Запись экрана без звука · укажите новое имя",.lpstrFile=path,
        .nMaxFile=MAX_PATH,.lpstrFilter=L"Видео AVI (MJPEG)\0*.avi\0",.lpstrDefExt=L"avi",
        .Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR};
    if(!GetSaveFileNameW(&dialog))return;
    recording=rd_record_create(path,frame_width,frame_height,GetTickCount64());
    if(!recording) {report(L"Для записи выберите новое имя файла AVI.");return;}
    rd_ui_recording(ui,1);
    report(L"Идёт запись видео без звука");
    send_quality(peer);
}

static void disable_agents(void) {
    if (IsWindow(rd_ui_get_window(ui))) SetWindowTextW(rd_ui_get_window(ui),L"Remote Desktop");
    rd_bridge_close(&bridge);
    free(snapshot);
    snapshot=NULL;
    snapshot_size=0;
}

static void settings(const rd_ui_config *config,void *ctx) {
    (void)ctx;
    quality[0]=(unsigned char)config->quality;
    quality[1]=(unsigned char)config->fps_limit;
    memcpy(default_quality,quality,2);
    automatic_out=config->automatic_out;
    per_device=config->per_device;
    if(!dialing&&peer&&peer->authenticated)profile_quality(1);
    want_audio=!!config->enable_audio;
    session_volume=config->volume;
    if (!want_audio) rd_sound_close(&audio);
    if (!dialing && peer && (access & RD_ACCESS_SOUND))
        rd_connection_send(peer,RD_MSG_SOUND_REQUEST,&want_audio,1);
    if (!dialing && peer && peer->authenticated && !address.files_only)
        send_quality(peer);
}

static rd_visit active_visit;
static void remember_address(unsigned rights) {
    if(!address.remember||strlen(address.id)!=9)return;
    rd_audit(RD_EVENT_CONNECT,rights,0,address.id);
    address.last_connected=(uint64_t)time(NULL);
    if(rd_ui_add_connection(ui,&address))return;
    active_visit=(rd_visit){.when=rd_catalog_time(),.access=rights};
    strcpy(active_visit.id,address.id);
    rd_book_commit(ui,NULL,0,&active_visit);
}

static void display_label(void) {
    wchar_t current[4]={0};
    if(displays.active)swprintf(current,4,L"%u",(unsigned)displays.active);
    HWND button=GetDlgItem(rd_ui_get_window(ui),RD_UI_BTN_DISPLAY);
    SetWindowTextW(button,current);
    EnableWindow(button,!switching&&displays.count!=1);
}
static int handle_ice(rd_connection *c,const uint8_t *p,size_t n){
    if(!rd_windows_peer(c)||!n)return -1;
    if(p[0]==RD_ICE_OFF&&n==1){
        direct_wanted=0;
        rd_direct_close(&direct);
        RemovePropW(rd_ui_get_window(ui),L"RD.Direct");
        return 0;
    }
    if(!direct_wanted)return 0;
    if(p[0]==RD_ICE_ACCEPT&&n==RD_DIRECT_KEY+1&&!direct){
        const char *stun=*network.second?network.second:network.relay;
        direct=rd_direct_open(0,p+1,loopback?NULL:stun,loopback);
        if(direct)return 0;
    }else if(p[0]==RD_ICE_SDP&&direct){
        if(!rd_direct_answer(direct,p,n))return 0;
    }else return -1;
    direct_wanted=0;
    rd_direct_close(&direct);
    unsigned char off=RD_ICE_OFF;
    return rd_connection_send(c,RD_MSG_DIRECT,&off,1);
}

static void discard_login(void) {
    SecureZeroMemory(&pending_login,sizeof(pending_login));
    awaiting_switch=switch_ready=0;
}

static int receive_message(rd_connection *c,const rd_message_header *h,const void *data,void *ctx) {
    (void)ctx;
    const unsigned char *p=data;
    last_packet=GetTickCount64();
    if(h->type==RD_MSG_DISCONNECT&&!h->payload_size){remote_closed=1;return -1;}
    if (h->type==RD_MSG_HELLO) return c->authenticated || h->payload_size ? -1 : 0;
    if(h->type==RD_MSG_SWITCH_LOGIN) {
        if(!awaiting_switch||switch_ready||!rd_switch_ack_peer(c)||c->authenticated||
           address.login_method!=RD_REQUEST||otp_requested||h->payload_size)return -1;
        switch_ready=1;
        return 0;
    }
    if(h->type==RD_MSG_TOTP_REQUEST) {
        if(c->authenticated||otp_requested||h->payload_size)return -1;
        discard_login();
        RemovePropW(rd_ui_get_window(ui),L"RD.OfferPassword");
        rd_ui_close_password(ui,0);
        ShowWindow(GetDlgItem(rd_ui_get_window(ui),RD_UI_BTN_LOGIN),SW_HIDE);
        otp_requested=1;
        char code[7]={0};
        int rc=rd_otp_prompt(rd_ui_get_window(ui),code);
        if(!rc)rc=rd_connection_send(c,RD_MSG_TOTP_CODE,code,6);
        SecureZeroMemory(code,sizeof(code));
        started=last_packet=GetTickCount64();
        return rc;
    }
    if(h->type==RD_MSG_AGENT_SCOPE){
        if(!rd_agent_peer(c)||h->payload_size!=1||p[0]>1)return -1;
        if(agent_limited!=p[0]&&bridge.pipe)disable_agents();
        agent_limited=p[0];return 0;
    }
    if (h->type==RD_MSG_ACCESS) {
        if (h->payload_size!=1 || (address.files_only ?
            p[0]!=(RD_ACCESS_FILES_ONLY|RD_ACCESS_EXCHANGE) : (!(p[0]&RD_ACCESS_VIEW)||p[0]>31))) return -1;
        if (!c->authenticated) {
            discard_login();
            c->authenticated=1;
            remember_address(p[0]);
            rd_ui_set_state(ui,RD_UI_STATE_CONNECTED,"Подключено");
            retries=0;
            if (!address.files_only && send_quality(c)) return -1;
            if(!address.files_only&&direct_allowed&&rd_windows_peer(c)){
                uint8_t want=RD_ICE_WANT;
                direct_wanted=1;
                if(rd_connection_send(c,RD_MSG_DIRECT,&want,1))return -1;
            }
        }
        access=p[0];
        if (!(access & RD_ACCESS_SOUND)) rd_sound_close(&audio);
        else if (want_audio) rd_connection_send(c,RD_MSG_SOUND_REQUEST,&want_audio,1);
        if (!(access & RD_ACCESS_EXCHANGE)) rd_file_close(&file);
        if (!(access & RD_ACCESS_AI)) disable_agents();
        rd_ui_set_access(ui,access);
        return 0;
    }
    if (!c->authenticated) return -1;
    if (address.files_only && h->type!=RD_MSG_FILE_TRANSFER && h->type!=RD_MSG_FILE_STATE &&
        h->type!=RD_MSG_FILE_DATA && h->type!=RD_MSG_CHAT && h->type!=RD_MSG_PONG) return -1;

    switch (h->type) {
    case RD_MSG_SOUND:
        if ((access & RD_ACCESS_SOUND) && want_audio && rd_sound_play(&audio,data,h->payload_size,session_volume)) {
            rd_sound_close(&audio);
            want_audio=0;
            rd_connection_send(c,RD_MSG_SOUND_REQUEST,&want_audio,1);
            report(L"Нет устройства воспроизведения");
        }
        return 0;
    case RD_MSG_AGENT_TEXT:{
        uint32_t ticket;
        if(!rd_agent_peer(c)||h->payload_size<=5||h->payload_size>RD_TEXT_LIMIT+5||p[4]>1)return -1;
        memcpy(&ticket,p,4);
        if(access&RD_ACCESS_AI)rd_bridge_text(&bridge,ticket,p[4],p+5,h->payload_size-5);
        return 0;
    }
    case RD_MSG_AI_CONFIRM:
    case RD_MSG_AI_RESPONSE: {
        uint32_t ticket;
        if (h->payload_size!=5 || p[4]>1) return -1;
        memcpy(&ticket,p,4);
        if (h->type==RD_MSG_AI_CONFIRM) {
            uint8_t reply[5];
            memcpy(reply,p,4);
            reply[4]=!!(access & RD_ACCESS_AI) && rd_bridge_pending(&bridge,ticket);
            return rd_connection_send(c,RD_MSG_AI_COMMIT,reply,sizeof(reply));
        }
        if (ticket==bridge.ticket) rd_bridge_answer(&bridge,p[4]);
        return 0;
    }
    case RD_MSG_DISPLAYS:
        if(!rd_connection_displays(c)||rd_displays_unpack(&displays,data,h->payload_size))return -1;
        display_label();
        return 0;
    case RD_MSG_DISPLAY_CHANGED:
        if(h->payload_size!=1 || p[0]>16 || (displays.count && p[0]>displays.count))return -1;
        if(!p[0]) {switching=0;display_label();report(L"Смена монитора недоступна");return 0;}
        end_recording(L"Запись завершена при смене монитора");
        displays.active=p[0];switching=2;display_label();
        frame_width=frame_height=0;
        report(L"Переключение монитора…");
        return 0;
    case RD_MSG_DIRECT:
        return handle_ice(c,p,h->payload_size);
    case RD_MSG_SCREEN_FRAME: {
        rd_frame_info info;
        rd_frame_wire_info wire;
        if(rd_frame_wire_unpack(data,h->payload_size,&wire))return -1;
        if(rd_windows_peer(c)){
            if(wire.frame_number==last_frame){
                uint32_t repeated=htonl(last_frame);
                return rd_connection_send(c,RD_MSG_ACK,&repeated,sizeof(repeated));
            }
            if(wire.frame_number!=last_frame+1)return -1;
            last_frame=wire.frame_number;
        }
        int encoded=wire.flags==RD_FRAME_FLAG_AVC||wire.flags==RD_FRAME_FLAG_HEVC;
        const uint8_t *pixels=NULL;
        if(encoded){
            if(!rd_windows_peer(c))return -1;
            if((bad_formats&wire.flags)||!rd_video_decode(&decoder,data,h->payload_size,&info,&pixels)){
                if(!(bad_formats&wire.flags)){
                    bad_formats|=wire.flags;
                    report(L"Переключение на совместимый формат видео");
                    if(send_format(c))return -1;
                }
                uint32_t rejected=htonl(wire.frame_number);
                return rd_connection_send(c,RD_MSG_ACK,&rejected,sizeof(rejected));
            }
        }else{
            rd_video_close(&decoder);
            if(rd_frame_decode(&image,data,h->payload_size,&info))return -1;
            pixels=image.pixels;
        }
        SetPropW(rd_ui_get_window(ui),L"RD.Format",(HANDLE)(UINT_PTR)wire.flags);
        rd_ui_video_bytes(ui,h->payload_size);
        rd_ui_update_frame(ui,&info,pixels);
        frame_width=(int)info.width;
        frame_height=(int)info.height;
        if(switching==2) {
            switching=0;display_label();
            wchar_t message[64];
            swprintf(message,64,L"Монитор %u  ·  %d × %d",(unsigned)displays.active,frame_width,frame_height);
            report(message);
        }
        if(!record_attempted&&automatic_out&&!recording) {
            record_attempted=1;
            recording=rd_auto_record(0,info.width,info.height,last_packet);
            if(recording)rd_ui_recording(ui,1);
            report(recording?L"Идёт запись в папку «Видео»":L"Не удалось создать файл записи");
        }
        if(!encoded&&recording && rd_record_write(recording,p+RD_FRAME_WIRE_HEADER_SIZE,h->payload_size-RD_FRAME_WIRE_HEADER_SIZE,
                                        info.width,info.height,last_packet))
            end_recording(L"Запись завершена · изменился формат кадра");
        snapshot_size=0;
        if (!encoded&&bridge.pipe&&!agent_limited && h->payload_size>RD_FRAME_WIRE_HEADER_SIZE) {
            size_t n=h->payload_size-RD_FRAME_WIRE_HEADER_SIZE;
            const uint8_t *jpeg=p+RD_FRAME_WIRE_HEADER_SIZE;
            if (n>2 && n<=RD_IMAGE_LIMIT && jpeg[0]==0xff && jpeg[1]==0xd8) {
                uint8_t *next=realloc(snapshot,n);
                if (next) {
                    snapshot=next;
                    memcpy(snapshot,jpeg,n);
                    snapshot_size=n;
                }
            }
        }
        uint32_t seq=htonl(info.frame_number);
        return rd_connection_send(c,RD_MSG_ACK,&seq,sizeof(seq));
    }
    case RD_MSG_PRINT_JOB:
    case RD_MSG_FILE_TRANSFER:
    case RD_MSG_FILE_STATE:
    case RD_MSG_FILE_DATA:
        if (!(access & RD_ACCESS_EXCHANGE)) return 0;
        return rd_board_message(&file,rd_ui_get_window(ui),c,h->type,data,h->payload_size,report);
    case RD_MSG_CHAT:
    case RD_MSG_CLIPBOARD:
        if (h->type!=RD_MSG_CHAT && !(access & RD_ACCESS_EXCHANGE)) return -1;
        if (rd_exchange_receive(rd_ui_get_window(ui),c,h->type,data,h->payload_size)<0)
            rd_ui_status(ui,L"Не удалось принять текст.");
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
    discard_login();
    if(active_visit.when){
        rd_audit(RD_EVENT_END,active_visit.access,0,active_visit.id);
        uint64_t now=rd_catalog_time();
        if(now>active_visit.when)active_visit.seconds=(unsigned)min((now-active_visit.when)/1000,31536000ULL);
        rd_book_commit(ui,NULL,0,&active_visit);
        active_visit=(rd_visit){0};
    }
    end_recording(L"Запись завершена");
    rd_chat_close();
    rd_sound_close(&audio);
    rd_file_close(&file);
    if (transport) rd_transport_destroy(transport);
    transport=NULL;
    peer=NULL;
    displays=(rd_displays){0};switching=0;agent_limited=0;
    if(IsWindow(rd_ui_get_window(ui)))display_label();
    disable_agents();
    frame_width=frame_height=0;
    access=0;
    rd_image_free(&image);
    rd_video_close(&decoder);bad_formats=0;
    rd_direct_close(&direct);last_frame=0;direct_wanted=0;
    retry_at=0;
    if(IsWindow(rd_ui_get_window(ui))){
        RemovePropW(rd_ui_get_window(ui),L"RD.Format");
        RemovePropW(rd_ui_get_window(ui),L"RD.Direct");
        RemovePropW(rd_ui_get_window(ui),L"RD.VideoChoice");
    }
    SecureZeroMemory(pairing,sizeof(pairing));
    if (text) rd_ui_set_state(ui,RD_UI_STATE_DISCONNECTED,text);
}

static unsigned __stdcall dial(void *unused) {
    (void)unused;
    rd_transport_config cfg;
    rd_transport_config_default(&cfg);
    dial_error="Не удалось загрузить настройки сети";
    int rc=rd_network_load(&network);
    if(rc==RD_NETWORK_MISSING)dial_error="Укажите сервер ID в настройках сети";
    if(rc)goto done;
    dial_error="Не удалось подготовить подключение";
    cfg.device_protocol=1;
    cfg.login_method=address.login_method;
    cfg.retry_lookup=retry_lookup;
    if(cfg.login_method==RD_PERSONAL) {
        if(rd_personal_key(address.id,password,pairing))goto done;
    } else if(cfg.login_method==RD_TEMPORARY && rd_password_key(address.id,password,pairing))goto done;
    SecureZeroMemory(password,sizeof(password));
    if(*network.relay) {
        rd_id_room(address.id,room);
        cfg.relay_room=room;
        if(rd_network_route(&network,address.id,0,loopback,&cfg))goto done;
        dial_error="Проверьте ID, пароль и доступность сервера ID";
    } else {
        dial_error="ID не найден. В настройках сети включён режим «Только локальная сеть».";
        if(rd_discovery_resolve(address.id,loopback,resolved,&cfg.port))goto done;
        cfg.bind_address=resolved;
        dial_error="Проверьте пароль и доступность удалённого компьютера";
    }
    cfg.pairing_key=pairing;
    cfg.on_message=receive_message;
    transport=rd_transport_create(&cfg);
    if (transport && !rd_transport_start(transport,NULL))
        peer=rd_transport_get_connection(transport);
done:
    SecureZeroMemory(password,sizeof(password));
    return 0;
}

static void begin_connection(const rd_connection_info *info,int switched) {
    if (dialing || peer || !info ||
        (info->login_method==RD_TEMPORARY&&!rd_password_valid(info->code))) return;
    retry_lookup=switched;
    memcpy(password,info->code,sizeof(password));
    address=*info;
    retries=remote_closed=0;
    direct_allowed=rd_network_option(L"direct");
    reconnect_allowed=rd_network_option(L"reconnect");
    record_attempted=0;
    memcpy(quality,default_quality,2);profile_quality(0);
    SecureZeroMemory(address.code,sizeof(address.code));
    cancelled=0;
    rd_ui_set_state(ui,RD_UI_STATE_CONNECTING,"Установка защищённого соединения…");
    dialing=(HANDLE)_beginthreadex(NULL,0,dial,NULL,0,NULL);
    if (!dialing) { SecureZeroMemory(password,sizeof(password));finish("Не удалось начать подключение"); }
}

static void start_connect(const char *host,uint16_t port,const rd_connection_info *info,void *ctx) {
    (void)ctx;
    (void)port;
    if(host)begin_connection(info,0);
}

static void switch_connection(void) {
    rd_connection_info next=pending_login;
    finish(NULL);
    begin_connection(&next,1);
    SecureZeroMemory(&next,sizeof(next));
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
    if (dialing || !peer || !peer->authenticated || switching || !(access & RD_ACCESS_CONTROL)) return;
    uint8_t bytes[RD_INPUT_SIZE];
    rd_input_pack(bytes,e);
    rd_connection_send(peer,RD_MSG_INPUT,bytes,sizeof(bytes));
}

static void drop_file(const wchar_t *path,void *ctx){
    (void)ctx;
    if(!dialing&&peer&&peer->authenticated&&(access&RD_ACCESS_EXCHANGE)&&
       IsWindowEnabled(GetDlgItem(rd_ui_get_window(ui),RD_UI_BTN_OFFER)))
        rd_file_offer_selected(&file,rd_ui_get_window(ui),peer,report,path);
}
static void action(int id,void *ctx) {
    (void)ctx;
    if(id==RD_UI_BTN_LOGIN&&!dialing&&peer&&!peer->authenticated&&!otp_requested&&!awaiting_switch&&
       rd_can_switch(peer)&&address.login_method==RD_REQUEST) {
        /* DialogBox runs a message loop. The original owner request stays
           live until Submit, including denial, TOTP and owner acceptance. */
        rd_connection_info next=address;
        if(rd_ui_prompt_password(ui,&next)&&peer&&!peer->authenticated&&!otp_requested&&
           address.login_method==RD_REQUEST&&!strcmp(next.id,address.id)) {
            if(rd_connection_send(peer,RD_MSG_SWITCH_LOGIN,NULL,0))finish("Соединение прервано");
            else {
                pending_login=next;
                awaiting_switch=1;
                RemovePropW(rd_ui_get_window(ui),L"RD.OfferPassword");
                ShowWindow(GetDlgItem(rd_ui_get_window(ui),RD_UI_BTN_LOGIN),SW_HIDE);
                rd_ui_status(ui,L"Вход по паролю…");
                if(!rd_switch_ack_peer(peer))switch_connection();
            }
        }
        SecureZeroMemory(&next,sizeof(next));
        return;
    }
    if (dialing || !peer || !peer->authenticated) return;
    if(id>=RD_UI_CODEC_BASE&&id<RD_UI_CODEC_BASE+4&&rd_windows_peer(peer)){
        codec_choice=id-RD_UI_CODEC_BASE;bad_formats=0;
        send_format(peer);
        if(bridge.pipe||recording||automatic_out)report(L"Для записи и ИИ используется JPEG");
        else if((codec_choice==1&&!(decoder_mask&RD_FRAME_FLAG_AVC))||
                (codec_choice==2&&!(decoder_mask&RD_FRAME_FLAG_HEVC)))report(L"Декодер недоступен. Используется JPEG.");
        return;
    }
    if(id==RD_UI_BTN_RECORD && !address.files_only) {toggle_recording();return;}
    if(id==RD_UI_BTN_DISPLAY || (id>=RD_UI_DISPLAY_BASE&&id<RD_UI_DISPLAY_BASE+RD_DISPLAY_LIMIT)) {
        if(address.files_only||switching||displays.count==1)return;
        HWND owner=rd_ui_get_window(ui);
        if(id==RD_UI_BTN_DISPLAY && displays.count) {
            HMENU menu=CreatePopupMenu();
            if(!menu)return;
            for(int i=0;i<displays.count;i++) {
                wchar_t label[80];
                swprintf(label,80,L"Монитор %d     %u × %u",i+1,(unsigned)displays.width[i],(unsigned)displays.height[i]);
                AppendMenuW(menu,MF_STRING|(displays.active==i+1?MF_CHECKED:0),RD_UI_DISPLAY_BASE+i,label);
            }
            RECT r;
            GetWindowRect(GetDlgItem(owner,RD_UI_BTN_DISPLAY),&r);
            id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,r.right,r.bottom,0,owner,NULL);
            DestroyMenu(menu);
            if(!id)return;
        }
        int index=id-RD_UI_DISPLAY_BASE;
        if(id!=RD_UI_BTN_DISPLAY && (index<0||index>=displays.count||index+1==displays.active))return;
        uint8_t selected=(uint8_t)(index+1);
        if(!rd_connection_send(peer,RD_MSG_RELEASE,NULL,0)&&
           !rd_connection_send(peer,RD_MSG_SELECT_DISPLAY,displays.count?&selected:NULL,displays.count?1:0)) {
            switching=1;display_label();report(L"Переключение монитора…");
        }
        return;
    }
    if (id==RD_UI_BTN_AI && (access & RD_ACCESS_AI)) {
        if (bridge.pipe) {
            disable_agents();
            send_format(peer);
            rd_ui_status(ui,L"Доступ ИИ-агентов отключён");
        } else if (MessageBoxW(rd_ui_get_window(ui),
            agent_limited?L"Подключить ИИ-агентов только к выбранному владельцем окну? Полные снимки недоступны. Каждое чтение и действие нужно подтвердить на удалённом ПК.":
            L"Разрешить локальным ИИ-агентам получать снимки этого экрана и запрашивать действия? "
            L"Содержимое экрана может попасть в контекст модели. Повторное нажатие отключит доступ.",
            L"Подключить ИИ-агентов",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
            if (rd_bridge_open(&bridge)) rd_ui_status(ui,L"Не удалось подключить ИИ-агентов");
            else {
                SetWindowTextW(rd_ui_get_window(ui),L"Remote Desktop   ·   Доступ ИИ-агентов включён");
                rd_ui_status(ui,L"Доступ ИИ-агентов включён. Нажмите ещё раз для отключения.");
                send_quality(peer);
            }
        }
        return;
    }
    if (id==RD_UI_RELEASE) {
        rd_connection_send(peer,RD_MSG_RELEASE,NULL,0);
        return;
    }
    rd_message_type type;
    if (id==RD_UI_BTN_CHAT) type=RD_MSG_CHAT;
    else if (!(access & RD_ACCESS_EXCHANGE)) return;
    else if (id==RD_UI_BTN_CLIPBOARD) type=RD_MSG_CLIPBOARD;
    else if (id==RD_UI_BTN_OFFER || (id>=BOARD_FOLDER&&id<=BOARD_SEND_FOLDER)) {
        rd_board_action(id,&file,rd_ui_get_window(ui),peer,report);
        last_packet=GetTickCount64();
        return;
    }
    else return;
    if (rd_exchange_send(rd_ui_get_window(ui),peer,type))
        rd_ui_status(ui,L"Не отправлено. Проверьте текст и соединение.");
    last_packet=GetTickCount64();
}

/* Lost transport never resumes authority. Retry ID lookup at most three times.
   As soon as a peer answers, a new owner decision and any configured OTP are
   required. A refusal, end message or user cancellation stops the sequence. */
static void lost_connection(const char *text){
    int retry=!cancelled&&!remote_closed&&reconnect_allowed&&retries<3&&!address.files_only&&
        ((peer&&peer->authenticated&&rd_windows_peer(peer))||(!peer&&retries));
    if(!retry){finish(text);return;}
    finish(NULL);
    char state[160];
    retries++;
    retry_at=GetTickCount64()+(2000u<<(retries-1));
    address.login_method=RD_REQUEST;
    record_attempted=0;
    snprintf(state,sizeof(state),"Связь прервалась. Новый запрос через %u с · попытка %d из 3",2u<<(retries-1),retries);
    rd_ui_set_state(ui,RD_UI_STATE_CONNECTING,state);
}
static int direct_tick(void){
    if(!direct)return 0;
    uint8_t signal[RD_DIRECT_SIGNAL];
    int n=rd_direct_offer(direct,signal);
    if(n<0){
        direct_wanted=0;
        rd_direct_close(&direct);
        uint8_t off=RD_ICE_OFF;
        return rd_connection_send(peer,RD_MSG_DIRECT,&off,1);
    }
    if(n&&rd_connection_send(peer,RD_MSG_DIRECT,signal,n))return -1;
    uint8_t *packet=NULL;uint32_t size=0;
    if(!rd_direct_read(direct,last_frame+1,&packet,&size))return 0;
    rd_message_header h={size,RD_MSG_SCREEN_FRAME,RD_PROTOCOL_VERSION};
    int result=receive_message(peer,&h,packet,NULL);
    free(packet);
    if(!result){
        rd_direct_confirm(direct,last_frame);
        SetPropW(rd_ui_get_window(ui),L"RD.Direct",(HANDLE)1);
    }
    return result;
}
static void tick(void *ctx) {
    (void)ctx;
    ULONGLONG now=GetTickCount64();
    if(retry_at){
        if(now<retry_at)return;
        retry_at=0;
        rd_ui_set_state(ui,RD_UI_STATE_CONNECTING,"Повторное подключение по ID…");
        dialing=(HANDLE)_beginthreadex(NULL,0,dial,NULL,0,NULL);
        if(!dialing){finish("Не удалось повторить подключение");return;}
    }
    if(rd_record_tick(recording,now))end_recording(L"Запись завершена");
    if (dialing) {
        if (WaitForSingleObject(dialing,0)!=WAIT_OBJECT_0) return;
        CloseHandle(dialing);
        dialing=NULL;
        retry_lookup=0;
        SecureZeroMemory(pairing,sizeof(pairing));
        if (cancelled || !peer) {
            lost_connection(cancelled ? "Подключение отменено" : dial_error);
            return;
        }
        otp_requested=0;
        if(rd_device_send(peer)){
            finish("Не удалось подтвердить ключ этого компьютера");return;
        }
        if(!address.files_only && address.login_method!=RD_REQUEST && rd_login_supported(peer) &&
            rd_connection_send(peer,RD_MSG_PASSWORD_LOGIN,NULL,0)) {
            finish("Не удалось запросить вход по паролю");return;
        }
        if(address.files_only && rd_connection_send(peer,RD_MSG_FILE_SESSION,NULL,0)) {
            finish("Не удалось запросить передачу файлов");
            return;
        }
        WSAAsyncSelect(peer->socket,rd_ui_get_window(ui),RD_SOCKET_EVENT,FD_READ|FD_WRITE|FD_CLOSE);
        started=last_packet=now;
        last_ping=0;
        char message[192]="Проверка доступа…";
        RemovePropW(rd_ui_get_window(ui),L"RD.OfferPassword");
        if(address.login_method==RD_REQUEST) {
            if(rd_can_switch(peer))SetPropW(rd_ui_get_window(ui),L"RD.OfferPassword",(HANDLE)1);
            char code[10];
            if(rd_login_code(peer,code)){finish("Не удалось проверить соединение");return;}
            snprintf(message,sizeof(message),"Запрос отправлен. Сверьте код с владельцем    %s",code);
        }
        rd_ui_set_state(ui,RD_UI_STATE_AUTHENTICATING,message);
    }
    if (!peer) return;
    if ((!peer->authenticated && now-started>65000) || now-last_packet>120000) {
        lost_connection("Время ожидания истекло");
        return;
    }
    /* A single frame spans multiple TLS records. Limit work per UI tick. */
    for (int i=0;i<96 && GetTickCount64()-now<14;++i) {
        int rc=rd_connection_poll(peer,0);
        if(switch_ready&&rc>=0){switch_connection();return;}
        if (rc<0) {
            lost_connection(peer->authenticated ? "Сеанс завершён" : "Подключение отклонено или прервано");
            return;
        }
        if (!rc) break;
    }
    now=GetTickCount64();
    if(peer->authenticated&&(access&RD_ACCESS_EXCHANGE))rd_file_tick(&file,peer,report);
    if(peer->authenticated&&direct_tick()){finish("Ошибка при получении видео");return;}
    if (peer->authenticated && now-last_ping>1500) {
        last_ping=now;
        rd_connection_send(peer,RD_MSG_PING,&now,sizeof(now));
    }
    if (bridge.pipe && (access & RD_ACCESS_AI) && peer->authenticated) {
        int closing=bridge.closing;
        bridge.restricted=agent_limited;
        bridge.displays=displays;
        rd_bridge_tick(&bridge,peer,frame_width,frame_height,snapshot,snapshot_size);
        if(!bridge.pipe){
            disable_agents();send_format(peer);
            rd_ui_status(ui,closing?L"Доступ ИИ отключён":L"Время ожидания ИИ-агента истекло");
        }
    }
}

int main(int argc,char **argv) {
    if(argc==5&&!strcmp(argv[1],"--finish-update"))return rd_update_worker();
    char id[10]={0};
    int outgoing=0,tray=0;
    HWND tab=NULL;
    for(int i=1;i<argc;i++) {
        if(!strcmp(argv[i],"--id") && i+1<argc) {
            if(rd_id_parse(argv[++i],id))return 2;
        } else if(!strcmp(argv[i],"--loopback"))loopback=1;
        else if(!strcmp(argv[i],"--outgoing"))outgoing=1;
        else if(!strcmp(argv[i],"--tab")&&i+1<argc){
            char *end=NULL;
            tab=(HWND)(UINT_PTR)strtoull(argv[++i],&end,10);
            if(!tab||*end)return 2;
        }
        else if(!strcmp(argv[i],"--tray"))tray=1;
        else {
            puts("rd-client [--id ID] [--outgoing] [--loopback] [--tray]");
            return strcmp(argv[i],"--help")?2:0;
        }
    }
    if((tab&&(!outgoing||tray))||!rd_tabs_configure(tab,loopback))return 2;
    int primary=!loopback&&!outgoing&&!*id;
    if(primary&&rd_background_existing(tray))return 0;
    if(rd_transport_init())return 1;
    rd_share_options(loopback,outgoing);
    DWORD pid;
    if (GetConsoleProcessList(&pid,1)==1) FreeConsole();
    rd_ui_config cfg;
    rd_ui_config_default(&cfg);
    rd_ui_callbacks callbacks={.on_connect=start_connect,.on_disconnect=disconnect,
        .on_action=action,.on_input=input,.on_drop=drop_file,.on_settings_changed=settings,.on_tick=tick};
    ui=rd_ui_create(&cfg,&callbacks);
    if (!ui) return 1;
    rd_ui_connect_prompt(ui,id,0);
    rd_background_init(rd_ui_get_window(ui),tray,primary);
    if(primary)rd_updates_init(rd_ui_get_window(ui));
    int rc=rd_ui_run(ui);
    if (dialing) {
        WaitForSingleObject(dialing,INFINITE);
        CloseHandle(dialing);
    }
    if(peer&&peer->authenticated)rd_connection_send(peer,RD_MSG_DISCONNECT,NULL,0);
    finish(NULL);
    if(primary)rd_account_close();
    rd_ui_destroy(ui);
    return rc;
}
