/* Outgoing phone sessions. The host always owns the granted access mask. */
#include <stdarg.h>
enum { BASE, SETTINGS, POINTER, DISPLAY, SOUND, RIGHTS, CHAT, FILES, DETAILS, LEAVE, WALK, PASTE, ACCEPT };
enum { CLOSE_KEYS, FUNCTION_KEYS, SOFT_KEYS, LINE_KEYS, CHAT_KEYS };
enum { TOOLS=1, INPUTS, SCREENS, DOCUMENTS, MESSAGES, ACTIONS, HANGUP };
enum { NONE, SURFACE, WHEEL, MOVE_WHEEL, OVERLAY, PAIR, BLOCKED };
typedef struct { SDL_FingerID id; float x,y; int down; } ContactPoint;
typedef struct {
    int width,height,bottom,panel,keyboard,mode,paused,follow,visible,quality,adaptive,sharp;
    int left,opened,branch,hover,hot,moving,step,unread,mods,pending,monitor_page,overlay;
    int scroll,chat_n,chat_offset,auto_keyboard,sound;
    unsigned rate;
    SDL_AudioDeviceID speaker;
    Uint32 stamp,notice_until,press_at,tap_at,hub_at,last_move,last_menu,last_adapt,requested;
    float zoom,ox,oy,pointer_x,pointer_y,anchor,cx,cy,inner,outer,hub,fit;
    float start_x,start_y,prev_x,prev_y,tap_x,tap_y,initial_span,span,scroll_delta;
    int cursor,dragging,moved,second,gesture,stack,mouse,prev_w,prev_h;
    SDL_Rect control;
    ContactPoint fingers[2];
    char notice[192],line[1025],chat[24][4097],clipboard[65537];
    unsigned char mine[24];
} Phone;
static Phone ph;
static void tip(const char *fmt,...) {
    va_list args;
    va_start(args,fmt);vsnprintf(ph.notice,sizeof(ph.notice),fmt,args);va_end(args);
    ph.notice_until=SDL_GetTicks()+2150;
}
static int can_drive(void){return app.state==ACTIVE&&!app.hosting&&(app.access&2)&&!ph.paused&&!ph.pending&&app.image;}
static void all_up(void) {
    if(app.state==ACTIVE&&!app.hosting&&(app.access&2))rd_send(&app,RD_MSG_RELEASE,NULL,0);
    ph.dragging=ph.mouse=ph.mods=ph.tap_at=0;
}
static void keypad(int what) {
    all_up();
    if(what!=ph.keyboard)memset(ph.line,0,sizeof(ph.line));
    ph.keyboard=what;
    if(what>=SOFT_KEYS) {
        SDL_Rect r={15,8,200,30};
        SDL_SetTextInputRect(&r);SDL_StartTextInput();
    } else SDL_StopTextInput();
}
static void panel(int which) {
    ph.opened=ph.branch=ph.hover=ph.overlay=0;
    ph.panel=which;
    ph.gesture=BLOCKED;
    keypad(which==CHAT?CHAT_KEYS:CLOSE_KEYS);
    if(which==CHAT)ph.unread=ph.chat_offset=0;
}
static void sound_off(void) {
    if(ph.speaker)SDL_CloseAudioDevice(ph.speaker);
    ph.speaker=ph.rate=ph.sound=0;
}
static void listen_pc(int enable) {
    if(enable&&!(app.access&16)){tip("Владелец должен разрешить звук ПК");return;}
    unsigned char on=!!enable;
    if(rd_send(&app,RD_MSG_SOUND_REQUEST,&on,1))return;
    if(!on)sound_off();else ph.sound=1;
}
enum { MUTE_PC_AUDIO=16 };
static void toggle_pc_audio(void) {
    if(!(app.access&16)){tip("Владелец должен разрешить звук ПК");return;}
    listen_pc(!ph.sound);
    if(ph.sound)book.touch_prefs&=~MUTE_PC_AUDIO;
    else book.touch_prefs|=MUTE_PC_AUDIO;
    library(1);
    tip(ph.sound?"Звук включён":"Звук выключен");
}
static void play_pcm(const unsigned char *p,unsigned n) {
    if(!ph.sound||!(app.access&16)||n<8||n>16388||(n%4))return;
    Uint32 rate;memcpy(&rate,p,4);rate=ntohl(rate);
    if(rate<8000||rate>192000)return;
    if(!ph.speaker) {
        SDL_AudioSpec want={0};
        want.freq=rate;want.channels=2;want.format=AUDIO_S16LSB;want.samples=1024;
        if(!SDL_WasInit(SDL_INIT_AUDIO))SDL_InitSubSystem(SDL_INIT_AUDIO);
        ph.speaker=SDL_OpenAudioDevice(NULL,0,&want,NULL,0);
        if(!ph.speaker){listen_pc(0);tip("Аудиовыход недоступен");return;}
        ph.rate=rate;SDL_PauseAudioDevice(ph.speaker,0);
    }
    if(ph.rate==rate){
        if(SDL_GetQueuedAudioSize(ph.speaker)>rate)SDL_ClearQueuedAudio(ph.speaker);
        SDL_QueueAudio(ph.speaker,p+4,n-4);
    }
}
static void push_quality(int preset) {
    static const unsigned char profiles[][2]={{48,22},{80,15},{92,12}};
    unsigned char q[]={profiles[preset][0],profiles[preset][1]};
    if(app.fast)q[1]=preset==0?60:preset==1?30:24;
    if(ph.sharp)q[0]=95;
    rd_send(&app,RD_MSG_QUALITY,q,2);
}
static void save_quality(int preset) {
    ph.quality=preset;
    int i=contact(app.target);
    if(i>=0&&book.per_device)book.people[i].quality=preset;else book.quality=preset;
    library(1);push_quality(preset);
}
static void add_line(const void *p,size_t n,int mine) {
    if(!n||n>4096||memchr(p,0,n))return;
    if(ph.chat_n==24){
        memmove(ph.chat,ph.chat+1,23*sizeof(ph.chat[0]));
        memmove(ph.mine,ph.mine+1,23);ph.chat_n--;
    }
    int at=ph.chat_n++;
    memcpy(ph.chat[at],p,n);ph.chat[at][n]=0;ph.mine[at]=mine;
    if(!mine&&ph.panel!=CHAT){ph.unread++;tip("Новое сообщение в чате");}
    if(ph.panel==CHAT)ph.chat_offset=0;
}
static void reset_view(void) {
    ph.zoom=1;ph.ox=ph.oy=0;
}
static void layout_frame(void) {
    if(!app.image||app.w<1||app.h<1)return;
    int w=ph.width,h=ph.bottom;
    ph.fit=SDL_min(w/(float)app.w,h/(float)app.h);
    int sw=SDL_max(1,(int)roundf(app.w*ph.fit*ph.zoom));
    int sh=SDL_max(1,(int)roundf(app.h*ph.fit*ph.zoom));
    float x=(w-sw)*.5f,y=w<h?0:(h-sh)*.5f;
    ph.ox=sw<=w?0:SDL_clamp(ph.ox,-x+w-sw,-x);
    ph.oy=sh<=h?0:SDL_clamp(ph.oy,-y+h-sh,-y);
    app.frame=(SDL_Rect){(int)roundf(x+ph.ox),(int)roundf(y+ph.oy),sw,sh};
}
static void magnify(float factor,float atx,float aty,float dx,float dy) {
    if(!app.image||!app.frame.w||!app.frame.h)return;
    float nx=(atx-app.frame.x)/app.frame.w,ny=(aty-app.frame.y)/app.frame.h;
    ph.zoom=SDL_clamp(ph.zoom*factor,1.f,6.f);
    layout_frame();
    ph.ox+=atx+dx-(app.frame.x+nx*app.frame.w);
    ph.oy+=aty+dy-(app.frame.y+ny*app.frame.h);
    layout_frame();
}
static void follow_pointer(void) {
    if(!ph.follow||ph.zoom<=1)return;
    float x=app.frame.x+ph.pointer_x*app.frame.w,y=app.frame.y+ph.pointer_y*app.frame.h;
    ph.ox+=SDL_clamp(x,30,ph.width-30)-x;
    ph.oy+=SDL_clamp(y,30,ph.bottom-30)-y;
    layout_frame();
}
static void phone_begin(int preset) {
    ph=(Phone){.pointer_x=.5f,.pointer_y=.5f,.anchor=.48f,.zoom=1,.quality=preset,
        .visible=1,.follow=1,.last_menu=SDL_GetTicks()};
    ph.mode=(book.touch_prefs&1);
    ph.auto_keyboard=!!(book.touch_prefs&2);
    ph.left=!!(book.touch_prefs&4);
    if(!(book.touch_prefs&8))ph.panel=WALK;
    SDL_StopTextInput();
}
static void save_input(void) {
    book.touch_prefs=(book.touch_prefs&MUTE_PC_AUDIO)|ph.mode|(ph.auto_keyboard<<1)|(ph.left<<2)|8;
    library(1);
}
#include "phone_media.h"
#include "phone_controls.h"
#include "phone_view.h"
static void phone_stop(void) {
    all_up();sound_off();media_stop();
    SDL_DestroyTexture(disc);disc=NULL;
    memset(&ph,0,sizeof(ph));
}
static void phone_access(unsigned next) {
    if((app.access&2)&&!(next&2)) {
        all_up();
        if(ph.keyboard!=CHAT_KEYS)keypad(CLOSE_KEYS);
        tip("Владелец оставил только просмотр");
    }
    if(!(next&8)){
        media_revoke();
        memset(ph.clipboard,0,sizeof(ph.clipboard));
        if(ph.panel==PASTE||ph.panel==ACCEPT)panel(BASE);
    }
    if(!(next&16))sound_off();
}
static int phone_packet(int type,const unsigned char *p,unsigned n) {
    switch(type){
    case RD_MSG_CURSOR:
        if(n==6&&app.phone_protocol&&!ph.pending){
            uint16_t pos[3];memcpy(pos,p,6);
            int screen=ntohs(pos[0]);
            ph.cursor=screen&&screen==app.displays.active;
            if(ph.cursor&&SDL_GetTicks()-ph.last_move>150){
                ph.pointer_x=ntohs(pos[1])/65535.f;ph.pointer_y=ntohs(pos[2])/65535.f;
                follow_pointer();
            }
        }
        break;
    case RD_MSG_PONG:
        if(n==8) {
            uint64_t stamp;memcpy(&stamp,p,8);
            Uint32 ping=SDL_GetTicks()-(Uint32)stamp;
            if(ping<30000){
                if(ph.adaptive&&SDL_GetTicks()-ph.last_adapt>5000){
                    push_quality(ping>300?0:ping>130?SDL_min(1,ph.quality):ph.quality);
                    ph.last_adapt=SDL_GetTicks();
                }
            }
        }
        break;
    case RD_MSG_SOUND:play_pcm(p,n);break;
    case RD_MSG_CHAT:add_line(p,n,0);break;
    case RD_MSG_CLIPBOARD:
        if((app.access&8)&&n&&n<=65536&&!memchr(p,0,n)&&!*ph.clipboard){
            memcpy(ph.clipboard,p,n);ph.clipboard[n]=0;
            tip("Получен текст. Откройте раздел «Файлы»");
        }
        break;
    case RD_MSG_FILE_TRANSFER:case RD_MSG_FILE_STATE:case RD_MSG_FILE_DATA:case RD_MSG_PRINT_JOB:
        return media_packet(type,p,n);
    }
    return 0;
}
