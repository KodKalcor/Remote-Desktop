#include "portable.h"
#include "rd_size.h"
#include <signal.h>
#include <ctype.h>
#include <math.h>
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static App app;
static int running=1,click,mx,my;
static int allowed_control;
static int broadcasting;
typedef struct { Uint32 start,frames,latency,fps,kbps; Uint64 bytes; } Playback;
static Playback video_stats;
static void measure(Uint32 now){
    Uint32 elapsed=now-video_stats.start;
    if(elapsed<1000)return;
    video_stats.fps=(Uint32)((Uint64)video_stats.frames*1000/elapsed);
    video_stats.kbps=(Uint32)(video_stats.bytes*8/elapsed);
    video_stats.start=now;
    video_stats.frames=0;video_stats.bytes=0;
}
static void color(unsigned rgb);
#include "widgets.h"
#include "library.h"
#include "sync.h"
#include "diagnostics.h"
#include "update.h"
#ifdef RD_PHONE
static void phone_stop(void);
#endif
static void stop(const char *text) {
#ifdef RD_PHONE
    if(!app.hosting&&app.state!=OFF)phone_stop();
#endif
#ifdef __IPHONEOS__
    if(broadcasting){broadcast_stop();broadcasting=0;}
#endif
    if(app.hosting)system_stop();
    if(previous_state==APPROVE)activity_note(RD_EVENT_DENIED);
    if(previous_state==ACTIVE)activity_note(RD_EVENT_END);
    previous_state=OFF;
    finish_visit();
    rd_end(&app);
    SDL_DestroyTexture(app.image);app.image=NULL;
    app.access=app.hosting=app.focus=app.mouse_down=0;
    app.state=OFF;pane=0;app.comparison[0]=0;app.personal=0;
    app.can_switch=app.switch_pending=app.redial=app.password_login=0;
    video_stats=(Playback){0};
    app.seq=app.ack=0;app.fast=0;app.pace=(rd_pacing){0};
    app.menu=app.switch_seq=0;
    app.displays=(rd_displays){0};
    app.frame=(SDL_Rect){0};
    mbedtls_platform_zeroize(app.pass,sizeof(app.pass));
    mbedtls_platform_zeroize(app.otp,sizeof(app.otp));
    SDL_StopTextInput();
    snprintf(app.status,sizeof(app.status),"%s",text);
}
static void color(unsigned rgb) {
    SDL_SetRenderDrawColor(app.render,rgb>>16,rgb>>8,rgb,255);
}
static void box(SDL_Rect r,int bg) {
    color(bg);SDL_RenderFillRect(app.render,&r);
}
static void select_field(int f) {
    app.focus=f;
    if(f)SDL_StartTextInput();else SDL_StopTextInput();
}
static char *value_of(int i) {
    return i==1?app.target:i==2?app.pass:i==3?app.otp:i==4?alias:i==5?newpass:i==6?repeat:
           i==7?group:i==8?draft_dav.folder:i==9?draft_dav.user:i==10?draft_dav.secret:filter_group;
}
static char *field(void){return value_of(app.focus);}
static void typed(const char *s) {
    while(*s&&app.focus) {
        char *buf=field();
        int n=(int)strlen(buf);
        unsigned char c=(unsigned char)*s++;
        if(app.focus>=4||app.focus==2) {
            int width=c<128?1:c<224?2:c<240?3:4;
            if(c<32||c==127)continue;
            int cap=app.focus==4?127:app.focus==7||app.focus==11?63:app.focus==8?1023:
                    app.focus==9?191:app.focus==10?255:192;
            if(n+width>cap||strlen(s)<(size_t)width-1)return;
            memcpy(buf+n,s-1,width);buf[n+width]=0;s+=width-1;
        } else if(app.focus==1&&n==9&&(c=='/'||c=='\n')){app.focus=2;app.personal=0;}
        else {
            if(isdigit(c)&&n<(app.focus==1?9:6)){buf[n]=c;buf[n+1]=0;}
        }
    }
}
static void edit(int i,int y,const char *hint) {
    SDL_Rect r={20,y,360,42};
    if(hit(r))select_field(i);
    rounded(r,9,i==app.focus?BLUE:LINE);
    SDL_Rect inner={21,y+1,358,40};rounded(inner,8,PAPER);
    char *value=value_of(i);
    char mask[30]={0};
    memset(mask,'*',SDL_min(strlen(value),sizeof(mask)-1));
    int visible=i==1||i==4||i==7||i==8||i==9||i==11;
    const char *part=value;
    if(visible&&strlen(value)>40){
        part=value+strlen(value)-40;
        while((*part&192)==128)part++;
    }
    label((SDL_Rect){34,y,331,42},*value?(visible?part:mask):hint,*value?INK:MUTED,20,1);
}
static void input(unsigned type,int x,int y,int key) {
    if(app.state!=ACTIVE||app.hosting||!(app.access&2))return;
    uint32_t v[5]={htonl(type),htonl(x),htonl(y),htonl(key),0};
    rd_send(&app,RD_MSG_INPUT,v,20);
}
static void capture(App *a);
static void connect_now(void) {
    if(app.state!=OFF&&app.state!=WAIT)return;
    if(strlen(app.target)!=9||!strcmp(app.target,app.id)) {
        strcpy(app.status,"Проверьте ID удалённого устройства");return;
    }
    if(*app.pass||app.state==WAIT) {
        int method=rd_password_method(app.pass,app.personal);
        if(method<0) {
            strcpy(app.status,"Пароль должен содержать от 8 символов");return;
        }
        app.personal=method==RD_PERSONAL;
    }
    if(app.state==WAIT){
        if(app.hosting||!app.can_switch||app.method!=RD_REQUEST||app.switch_pending)return;
        select_field(0);
        if(rd_send(&app,RD_MSG_SWITCH_LOGIN,NULL,0)){stop("Связь прервана");return;}
        app.switch_pending=1;
        strcpy(app.status,"Вход по паролю…");
        return;
    }
    select_field(0);
    strcpy(app.status,"Подключение...");
    if(rd_open(&app))stop("Не удалось подключиться");
}
static void approve(int control) {
    if(!app.hosting||app.state!=APPROVE)return;
    mbedtls_platform_zeroize(app.pass,sizeof(app.pass));
#ifdef __IPHONEOS__
    if(broadcasting) {
        if(!broadcast_allow()){stop("Запрос трансляции завершён");return;}
        app.access=1;app.state=ACTIVE;strcpy(app.status,"Остановить показ можно в Пункте управления");
        return;
    }
    control=0;
#elif defined(__ANDROID__)
    if(control<0)control=touch_available();
#endif
    if(!system_ready(control>0)){stop("Проверьте разрешения системы");return;}
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
    if(control<0)control=system_has_control();
    if(!system_displays(&app.displays)){stop("No usable display");return;}
#endif
    app.access=control?3:1;
    app.state=ACTIVE;
    app.quality=72;app.fps=15;
    strcpy(app.status,"Вы можете завершить сеанс в любое время");
#ifdef __ANDROID__
    /* Do not advertise control until MediaProjection has delivered a frame. */
    app.started=SDL_GetTicks();
    strcpy(app.status,"Подтвердите показ экрана в Android");
    return;
#endif
    unsigned char access=app.access;
    if(rd_send(&app,RD_MSG_ACCESS,&access,1))return;
    if(app.displays.count&&rd_supports_displays(&app)) {
        uint8_t list[RD_DISPLAYS_WIRE_SIZE];
        int n=rd_displays_pack(list,&app.displays);
        if(n<0||rd_send(&app,RD_MSG_DISPLAYS,list,n)){stop("Display list unavailable");return;}
    }
    app.last=SDL_GetTicks();
    app.quality=72;app.fps=15;
}
static void check_password_login(void){
    if(!app.hosting||app.state!=APPROVE||!app.password_login||confirm_password)return;
    /* Only the TLS worker or the authenticated ReplayKit handoff sets this
       flag. A request-only channel must always wait for a local decision. */
    if(!broadcasting&&(app.method!=RD_TEMPORARY&&app.method!=RD_PERSONAL))return;
    approve(-1);
}
#include "home.h"
#ifndef RD_PHONE
#include "desktop_settings.h"
#endif
#ifdef RD_PHONE
static int vk(SDL_Keycode k);
#include "phone.h"
#include "safe_layout.h"
static int phone_layout(int width,int height,int viewer){
#ifdef __ANDROID__
    static int bars=-1;
    if(bars!=(night||viewer)){bars=night||viewer;system_bars(bars);}
    SDL_Rect safe=android_safe_area(width,height);
#elif defined(__IPHONEOS__)
    SDL_Rect safe=ios_safe_area(app.window,width,height,night||viewer);
#else
    SDL_Rect safe={0,0,width,height};
#endif
    SafeLayout next=make_safe_layout(width,height,safe,viewer);
    SDL_GetWindowSize(app.window,&next.window_w,&next.window_h);
    if(!SDL_RectEquals(&safe_layout.content,&next.content)||safe_layout.w!=next.w||safe_layout.h!=next.h){
        if(viewer&&safe_layout.w)cancel_contacts();
        ph.stack=0;click=0;
    }
    safe_layout=next;
    return next.w&&next.h;
}
#endif
static void end_viewport(void){
#ifdef RD_PHONE
    SDL_RenderSetClipRect(app.render,NULL);
    if(safe_layout.w)SDL_RenderSetScale(app.render,1,1);
#endif
    SDL_RenderSetViewport(app.render,NULL);
}
static void screen(int w,int h) {
    color(BG);SDL_RenderClear(app.render);
#ifdef RD_PHONE
    if(safe_layout.w){
        if(app.state==ACTIVE&&!app.hosting){color(0x040609);SDL_RenderClear(app.render);}
        else if(app.state==OFF&&h<=834){box((SDL_Rect){0,0,safe_layout.width,safe_layout.content.y+1},PAPER);}
    }
#endif
    if(app.state==ACTIVE && !app.hosting) {
        measure(SDL_GetTicks());
#ifdef RD_PHONE
        safe_viewport(app.render,&safe_layout,(SDL_Rect){0,0,w,h});
        phone_draw(w,h);
        end_viewport();
#else
        int blue=0x2566cd,navy=0x142a43,red=0xc23444;
        box((SDL_Rect){0,0,w,h},0x101924);
        if(app.image && app.w && app.h) {
            double scale=SDL_min((double)w/app.w,(double)(h-62)/app.h);
            int sw=app.w*scale,sh=app.h*scale;
            app.frame=(SDL_Rect){(w-sw)/2,52+(h-62-sh)/2,sw,sh};
            SDL_RenderCopy(app.render,app.image,NULL,&app.frame);
        }
        if(app.displays.count>1) {
            char title[32];
            snprintf(title,sizeof(title),"Экран %u / %u",app.displays.active,app.displays.count);
            if(button(7,4,126,title,navy))app.menu=!app.menu;
        } else text((SDL_Rect){6,3,130,42},app.access&2?"Управление":"Просмотр",0xffffff,1.5);
        if(w>=645){
            char details[96];
            snprintf(details,sizeof(details),"%u мс  ·  %u FPS  ·  %.1f Мбит/с",video_stats.latency,video_stats.fps,video_stats.kbps/1000.);
            label((SDL_Rect){137,4,w-408,42},details,0xd1e4ff,17,0);
        }
        if(button(w-260,4,106,"Клавиатура",blue)) {
            if(SDL_IsTextInputActive())SDL_StopTextInput();else SDL_StartTextInput();
        }
        if(button(w-147,4,135,"Завершить",red))stop("Соединение закрыто");
        if(app.menu) {
            for(int i=0;i<app.displays.count;i++) {
                char label[32];
                snprintf(label,sizeof(label),"%d. %u x %u",i+1,app.displays.width[i],app.displays.height[i]);
                Uint8 id=i+1;
                if(button(6+(i/8)*194,55+(i%8)*47,190,label,app.displays.active==id?blue:navy)){
                    app.menu=0;
                    if(id!=app.displays.active) {
                        rd_send(&app,RD_MSG_RELEASE,NULL,0);
                        rd_send(&app,RD_MSG_SELECT_DISPLAY,&id,1);
                    }
                    break;
                }
            }
            if(click)app.menu=0;
        }
#endif
        return;
    }
#ifndef RD_PHONE
    if(app.state==OFF){
        int index=desktop_index();
        if(index>=0){desktop_settings(w,h,index);return;}
        if(!pane&&w>=744&&button(w-161,14,144,"Настройки",TINT)){navigate(2);return;}
    }
#endif
    int width=400,x=(w-width)/2,y=SDL_max(0,(h-834)/2);h=SDL_min(h,834);
    if(app.state==OFF&&slide_from){
        Uint32 elapsed=SDL_GetTicks()-page_change;
        if(elapsed<150){
            float remaining=(150-elapsed)/150.f;
            x+=(int)(slide_from*22*remaining*remaining*remaining);
        }else slide_from=0;
    }
    SDL_Rect area={x,y,width,h};
#ifdef RD_PHONE
    safe_viewport(app.render,&safe_layout,area);
#else
    SDL_RenderSetViewport(app.render,&area);
#endif
    mx-=x;my-=y;
    if(app.state==OFF){
        home(h);
        const char *notice=NULL;
#ifndef RD_PHONE_TEST
        if(!pane&&!app.focus)notice=update_notice();
#endif
        if(notice){
            rounded((SDL_Rect){18,h-49,364,41},12,GREEN);
            label((SDL_Rect){24,h-49,352,41},notice,ACCENT_TEXT,18,0);
        }else if(pane!=1)label((SDL_Rect){14,h-43,372,31},app.status,MUTED,17,0);
        end_viewport();return;
    }
    char id[16];format_id(id,app.hosting?app.id:app.target);
    const char *heading=app.hosting?(app.state==APPROVE?"Запрос на подключение":"Ваш ID"):
        app.state==WAIT&&app.method==RD_REQUEST?"Запрос отправлен":"Подключение";
    label((SDL_Rect){14,23,372,38},heading,MUTED,21,0);
    label((SDL_Rect){14,61,372,43},id,BLUE,32,0);
    if(app.comparison[0]&&(app.state==APPROVE||app.state==WAIT)&&!app.switch_pending){
        char code[110];snprintf(code,sizeof(code),"Код для сверки    %s",app.comparison);
        rounded((SDL_Rect){20,122,360,49},12,PAPER);
        label((SDL_Rect){29,125,342,43},code,INK,23,0);
    }
    if(app.state==WAIT&&app.can_switch&&!app.switch_pending) {
        label((SDL_Rect){14,180,372,36},"Дождитесь ответа или введите пароль",MUTED,18,0);
        password_fields(222);
    } else if(app.state==VERIFY) {
        edit(3,128,"Код аутентификатора");
        if(button(20,186,360,"Проверить",BLUE)&&strlen(app.otp)==6) {
            select_field(0);app.state=WAIT;
            rd_send(&app,RD_MSG_TOTP_CODE,app.otp,6);
            mbedtls_platform_zeroize(app.otp,sizeof(app.otp));
            strcpy(app.status,"Проверка кода…");
        }
    } else if(app.state==APPROVE) {
        if(!app.comparison[0])label((SDL_Rect){20,122,360,49},"Пароль принят",GREEN,22,0);
        label((SDL_Rect){10,181,380,37},"Разрешить доступ к экрану?",INK,22,0);
#ifdef __ANDROID__
        if(touch_available()) {
            if(button(20,232,360,"Управление в выбранных приложениях",BLUE))approve(1);
            if(button(20,285,360,"Только просмотр",TINT))approve(0);
        } else {
            if(button(20,232,360,"Разрешить просмотр",BLUE))approve(0);
            if(button(20,285,360,"Настроить управление с ПК",TINT))touch_settings();
        }
#else
        if(allowed_control) {
            if(button(20,232,360,"Разрешить управление",BLUE))approve(1);
            if(button(20,285,360,"Только просмотр",TINT))approve(0);
        } else if(button(20,232,360,broadcasting?"Разрешить показ экрана":"Разрешить просмотр",BLUE))approve(0);
#endif
    } else if(app.state==ACTIVE && app.hosting) {
        char title[80]="ИДЁТ ПОКАЗ ЭКРАНА";
#ifdef __ANDROID__
        if(!app.seq)strcpy(title,"ОЖИДАНИЕ РАЗРЕШЕНИЯ");
#endif
        if(app.displays.count>1)snprintf(title,sizeof(title),"ПОКАЗ ЭКРАНА %u / %u",app.displays.active,app.displays.count);
        text((SDL_Rect){15,155,370,60},title,RED,2.35f);
        text((SDL_Rect){15,215,370,60},app.access&2?"Управление разрешено":"Только просмотр",INK,1.7);
        if((app.access&2)&&button(20,295,360,"Отключить управление",TINT)) {
            system_release();
#ifdef __ANDROID__
            stop("Управление и показ отключены");end_viewport();return;
#endif
            app.access=1;activity_note(RD_EVENT_PERMISSION);unsigned char v=1;rd_send(&app,RD_MSG_ACCESS,&v,1);
        }
    } else if(app.hosting && app.state==DIAL && !app.redial) {
        char code[32];
        snprintf(code,sizeof(code),"%.4s-%.4s-%.4s-%.4s",app.pass,app.pass+4,app.pass+8,app.pass+12);
        label((SDL_Rect){20,121,360,40},"Одноразовый пароль",MUTED,19,0);
        label((SDL_Rect){20,164,360,49},code,BLUE,26,0);
        label((SDL_Rect){20,222,360,37},confirm_password?"Вы подтверждаете каждый запрос.":
            "С паролем вход без подтверждения.",INK,18,0);
        mbedtls_platform_zeroize(code,sizeof(code));
    } else label((SDL_Rect){20,195,360,60},app.state==WAIT&&!app.switch_pending?
        "Ожидание ответа":"Подключение…",INK,21,0);
    if(app.state!=OFF&&button(20,391,360,app.state==ACTIVE?"Завершить":app.state==APPROVE?"Отклонить":"Отмена",RED))
        stop(app.state==APPROVE?"Подключение отклонено":"Сеанс завершён");
    label((SDL_Rect){12,450,376,43},app.status,MUTED,17,0);
    end_viewport();
}
int rd_receive(App *a,int type,const unsigned char *p,unsigned n) {
    if(type==RD_MSG_DISCONNECT)return -1;
    if(type==RD_MSG_PASSWORD_LOGIN||type==RD_MSG_SWITCH_LOGIN)return -1; /* handled by link.c */
    if(!a->hosting && type==RD_MSG_HELLO && !n && a->state==WAIT)return 0;
    if(!a->hosting && type==RD_MSG_TOTP_REQUEST && a->state==WAIT && !n) {
        mbedtls_platform_zeroize(a->pass,sizeof(a->pass));
        a->can_switch=a->switch_pending=a->personal=0;
        a->state=VERIFY;select_field(3);strcpy(a->status,"Введите код второго фактора");return 0;
    }
    if(!a->hosting && type==RD_MSG_ACCESS && (a->state==WAIT||a->state==ACTIVE) && n==1 && (p[0]&1) && p[0]<=31) {
        if(a->state==WAIT) {
            mbedtls_platform_zeroize(a->pass,sizeof(a->pass));
            a->can_switch=a->switch_pending=a->personal=0;
            select_field(0);
            click=0;
            a->state=ACTIVE;
            video_stats=(Playback){.start=SDL_GetTicks()};
            int idx=remember(p[0]);
            int preset=idx>=0&&book.per_device?book.people[idx].quality:book.quality;
#ifdef RD_PHONE
            phone_begin(preset);
#endif
            unsigned char quality[]={preset==0?48:preset==1?80:92,preset==0?22:preset==1?15:12};
            if(a->fast)quality[1]=preset==0?60:preset==1?30:24;
            rd_send(a,RD_MSG_QUALITY,quality,2);
        }
#ifdef RD_PHONE
        int start_audio=!(a->access&16)&&(p[0]&16)&&!(book.touch_prefs&MUTE_PC_AUDIO);
        phone_access(p[0]);
#endif
        a->access=p[0];
#ifdef RD_PHONE
        if(start_audio)listen_pc(1);
#endif
        return 0;
    }
    if(a->state!=ACTIVE)return -1;
    if(a->hosting) {
        if(type==RD_MSG_PING && n==8)return rd_send(a,RD_MSG_PONG,p,n);
        if(type==RD_MSG_ACK&&n==4) {
            uint32_t seq;memcpy(&seq,p,4);
            if(ntohl(seq)-a->ack==1 && a->ack!=a->seq) {
                a->ack++;
                rd_pacing_ack(&a->pace,a->ack,SDL_GetTicks64());
                if(a->ack==a->switch_seq)a->switch_seq=0;
            }
            return 0;
        }
        if(type==RD_MSG_QUALITY&&n==2 && p[0]>=20&&p[0]<=95 && p[1]>=1 && p[1]<=(a->fast?60:30)) {
            a->quality=p[0];a->fps=p[1];return 0;
        }
        if(type==RD_MSG_INPUT&&n==20&&(a->access&2)&&a->seq&&!a->switch_seq) {
            uint32_t v[5];memcpy(v,p,20);
            for(int i=0;i<5;i++)v[i]=ntohl(v[i]);
            if((v[0]<4 && v[1]<=65535&&v[2]<=65535&&v[3]<=4) ||
                ((v[0]==4||v[0]==5)&&v[1]<=255))system_input(v);
            return 0;
        }
        if(type==RD_MSG_RELEASE)system_release();
        if(type==RD_MSG_SELECT_DISPLAY) {
            unsigned char v=0;
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
            if(n<=1&&a->displays.count>1&&!a->switch_seq) {
                unsigned id=n?p[0]:a->displays.active%a->displays.count+1;
                if(id&&id<=a->displays.count&&id!=a->displays.active) {
                    system_release();
                    if(system_select(id-1)) {
                        v=a->displays.active=id;
                        a->switch_seq=a->seq+1;
                    }
                }
            }
#endif
            return rd_send(a,RD_MSG_DISPLAY_CHANGED,&v,1);
        }
        return 0;
    }
    if(type==RD_MSG_DISPLAYS)return rd_displays_unpack(&a->displays,p,n);
    if(type==RD_MSG_DISPLAY_CHANGED) {
        if(n!=1||p[0]>a->displays.count)return -1;
#ifdef RD_PHONE
        ph.pending=0;
        if(!p[0])tip("Не удалось сменить монитор");
        else {ph.cursor=0;ph.pointer_x=ph.pointer_y=.5f;reset_view();free(clip.jpg);clip.jpg=NULL;clip.size=0;}
#endif
        if(p[0]){a->displays.active=p[0];a->frame=(SDL_Rect){0};SDL_DestroyTexture(a->image);a->image=NULL;}
        return 0;
    }
    if(type==RD_MSG_PONG&&n==8){
        uint64_t stamp;memcpy(&stamp,p,8);
        Uint32 rtt=SDL_GetTicks()-(Uint32)stamp;
        if(rtt<30000)video_stats.latency=rtt;
    }
    if(type==RD_MSG_SCREEN_FRAME) {
        rd_frame_wire_info f;
        int w,h,c;
        if(rd_frame_wire_unpack(p,n,&f)||f.width>4096||f.height>4096||f.flags!=RD_FRAME_FLAG_JPEG||
           f.data_size>RD_MAX_PAYLOAD)return -1;
        const unsigned char *jpeg=p+RD_FRAME_WIRE_HEADER_SIZE;
        if(!stbi_info_from_memory(jpeg,f.data_size,&w,&h,&c) || w!=(int)f.width || h!=(int)f.height)return -1;
        unsigned char *pixels=stbi_load_from_memory(jpeg,f.data_size,&w,&h,&c,4);
        if(!pixels)return -1;
        int first=!a->image;
        if(first || w!=a->w || h!=a->h) {
            SDL_DestroyTexture(a->image);
            a->image=SDL_CreateTexture(a->render,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,w,h);
            if(a->image)SDL_SetTextureScaleMode(a->image,SDL_ScaleModeLinear);
            a->w=w;a->h=h;
        }
        int err=!a->image || SDL_UpdateTexture(a->image,NULL,pixels,w*4);
        if(!err){video_stats.frames++;video_stats.bytes+=n;}
        stbi_image_free(pixels);
#ifdef RD_PHONE
        if(!err){
            media_frame(jpeg,f.data_size);
            if(first&&!ph.panel&&ph.auto_keyboard&&can_drive())keypad(SOFT_KEYS);
        }
#endif
        uint32_t seq=htonl(f.frame_number);
        return err?-1:rd_send(a,RD_MSG_ACK,&seq,4);
    }
#ifdef RD_PHONE
    return phone_packet(type,p,n);
#else
    if(type==RD_MSG_FILE_TRANSFER||type==RD_MSG_PRINT_JOB) {
        unsigned char refused=0;return rd_send(a,RD_MSG_FILE_STATE,&refused,1);
    }
    return 0;
#endif
}
typedef struct {unsigned char *p;size_t size,capacity;bool bad;} Frame;
static void write_jpg(void *ctx,void *buf,int n) {
    Frame *f=ctx;
    if(f->bad||!n)return;
    size_t end;
    if(n<0||!rd_size_add(f->size,(size_t)n,&end)||end>RD_MAX_PAYLOAD){f->bad=true;return;}
    if(end>f->capacity) {
        size_t capacity=end*2+16384;
        if(capacity>RD_MAX_PAYLOAD)capacity=RD_MAX_PAYLOAD;
        unsigned char *p=realloc(f->p,capacity);
        if(!p){f->bad=true;return;}
        f->capacity=capacity;
        f->p=p;
    }
    memcpy(f->p+f->size,buf,n);f->size=end;
}
static void capture(App *a) {
    int w,h;unsigned char *rgb=NULL;
    int rc=system_capture(&rgb,&w,&h);
    if(rc<0){stop("Показ остановлен");return;}
    if(!rc||!rgb)return;
#ifdef __ANDROID__
    if(!a->seq) {
        unsigned char access=a->access;
        if(rd_send(a,RD_MSG_ACCESS,&access,1)){free(rgb);return;}
        strcpy(a->status,"Завершить сеанс можно в уведомлении");
    }
#endif
    Frame f={.size=RD_FRAME_WIRE_HEADER_SIZE};
    int ok=stbi_write_jpg_to_func(write_jpg,&f,w,h,3,rgb,rd_pacing_quality(&a->pace,a->quality));
    free(rgb);
    if(!ok||f.bad||!f.p){free(f.p);stop("Cannot encode frame");return;}
    rd_frame_wire_pack(f.p,w,h,w*4,0,RD_FRAME_FLAG_JPEG,++a->seq,(uint64_t)SDL_GetTicks()*1000,
                       (uint32_t)(f.size-RD_FRAME_WIRE_HEADER_SIZE));
    rd_pacing_sent(&a->pace,a->seq,SDL_GetTicks64());
    rd_send(a,RD_MSG_SCREEN_FRAME,f.p,(unsigned)f.size);free(f.p);
}
static int vk(SDL_Keycode k) {
    if(k>='a'&&k<='z')return k-32;
    if(k>='0'&&k<='9')return k;
    switch(k) {
    case SDLK_RETURN:return 13;case SDLK_BACKSPACE:return 8;case SDLK_TAB:return 9;
    case SDLK_ESCAPE:return 27;case SDLK_SPACE:return 32;case SDLK_DELETE:return 46;
    case SDLK_LSHIFT:case SDLK_RSHIFT:return 16;
    case SDLK_LCTRL:case SDLK_RCTRL:return 17;
    case SDLK_LALT:case SDLK_RALT:return 18;
    case SDLK_LEFT:return 37;case SDLK_UP:return 38;case SDLK_RIGHT:return 39;case SDLK_DOWN:return 40;
    }
    return 0;
}
static void events(SDL_Event e) {
#ifdef RD_PHONE
    if(!content_event(&safe_layout,&e)){
        /* Leaving the usable area must release held buttons without turning
           a swipe on the home indicator into a click on the remote PC. */
        if(app.state==ACTIVE&&!app.hosting){
            int finger=e.type==SDL_FINGERUP||e.type==SDL_FINGERMOTION;
            int mouse=(e.type==SDL_MOUSEBUTTONUP&&e.button.which!=SDL_TOUCH_MOUSEID)||
                      (e.type==SDL_MOUSEMOTION&&e.motion.which!=SDL_TOUCH_MOUSEID);
            if(finger){
                for(int i=0;i<2;i++)if(ph.fingers[i].down&&ph.fingers[i].id==e.tfinger.fingerId){
                    cancel_contacts();break;
                }
            }else if(mouse&&(ph.mouse||ph.gesture==WHEEL||ph.gesture==MOVE_WHEEL||ph.gesture==OVERLAY))
                cancel_contacts();
        }
        return;
    }
#endif
    if(e.type==SDL_QUIT)running=0;
#ifdef RD_PHONE
    if(app.state==ACTIVE&&!app.hosting){
        if(e.type==SDL_APP_WILLENTERBACKGROUND)all_up();
        phone_events(e);return;
    }
#endif
    if(e.type==SDL_KEYDOWN&&e.key.keysym.sym==SDLK_AC_BACK&&app.state!=OFF){stop("Сеанс завершён");return;}
#if defined(__IPHONEOS__)
    if(e.type==SDL_APP_WILLENTERBACKGROUND&&app.link)stop("Sharing stopped in the background");
#endif
    if(e.type==SDL_MOUSEWHEEL&&app.state==ACTIVE&&!app.hosting&&(app.access&2)&&app.frame.w) {
        int x,y;SDL_GetMouseState(&x,&y);
        x=SDL_clamp((x-app.frame.x)*65535/app.frame.w,0,65535);
        y=SDL_clamp((y-app.frame.y)*65535/app.frame.h,0,65535);
        uint32_t v[5]={htonl(3),htonl(x),htonl(y),0,htonl(SDL_clamp(e.wheel.y,-10,10)*120)};
        rd_send(&app,RD_MSG_INPUT,v,20);
    }
    if(e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST&&app.state==ACTIVE&&!app.hosting)
        rd_send(&app,RD_MSG_RELEASE,NULL,0);
    if(e.type==SDL_TEXTINPUT && app.focus)typed(e.text.text);
    if(e.type==SDL_KEYDOWN||e.type==SDL_KEYUP) {
        int down=e.type==SDL_KEYDOWN;
        SDL_Keycode k=e.key.keysym.sym;
        if(app.state==ACTIVE&&!app.hosting) {
            int v=vk(k);if(v)input(down?4:5,v,0,0);
        } else if(down) {
            if(k==SDLK_BACKSPACE&&app.focus) {char *f=field();size_t n=strlen(f);if(n){do {n--;}while(n&&(f[n]&192)==128);f[n]=0;}}
            if(k==SDLK_TAB&&pane==9&&!*current_dav.user&&!sync_thread)select_field(app.focus>=8&&app.focus<10?app.focus+1:8);
            if(k==SDLK_TAB&&pane==5)select_field(app.focus==4?7:4);
            if(k==SDLK_TAB&&pane==6)select_field(app.focus==5?6:5);
#ifndef RD_PHONE
            if(app.state==OFF){
                desktop_key(k);
                if(k==SDLK_COMMA&&(e.key.keysym.mod&(KMOD_CTRL|KMOD_GUI)))navigate(2);
                if(k==SDLK_ESCAPE&&desktop_index()>=0){desktop_switch(-1);return;}
            }
#endif
            if((k==SDLK_ESCAPE||k==SDLK_AC_BACK)&&app.state==OFF){if(pane||app.focus)navigate(0);else running=0;}
            if(k==SDLK_RETURN&&((app.state==OFF&&(pane==0||pane==4))||
               (app.state==WAIT&&app.can_switch&&app.focus==2)))connect_now();
            if(k==SDLK_ESCAPE&&app.state!=OFF)stop("Отменено");
            if(k==SDLK_v&&app.focus&&(e.key.keysym.mod&(KMOD_CTRL|KMOD_GUI))) {
                char *s=SDL_GetClipboardText();if(s){typed(s);SDL_free(s);}
            }
        }
    }
    if(e.type==SDL_MOUSEBUTTONDOWN||e.type==SDL_MOUSEBUTTONUP||e.type==SDL_MOUSEMOTION) {
        int motion=e.type==SDL_MOUSEMOTION,down=e.type==SDL_MOUSEBUTTONDOWN;
        mx=motion?e.motion.x:e.button.x;my=motion?e.motion.y:e.button.y;
        SDL_Rect r=app.frame;
        if(app.state==ACTIVE&&!app.hosting&&!app.menu&&r.w&&r.h&&
           ((mx>=r.x&&mx<r.x+r.w&&my>=r.y&&my<r.y+r.h)||app.mouse_down)) {
            int x=SDL_clamp((mx-r.x)*65535/r.w,0,65535),y=SDL_clamp((my-r.y)*65535/r.h,0,65535);
            if(!motion)app.mouse_down=down;
            input(motion?0:down?1:2,x,y,!motion&&e.button.button==SDL_BUTTON_RIGHT);
        } else if(down)click=1;
    }
}
int main(int argc,char **argv) {
#ifdef RD_VERSION
    if(argc==2&&!strcmp(argv[1],"--version")) {
        puts("Remote Desktop " RD_VERSION " | VARNETH INTERACTIVE | https://varneth.ru/");
        return 0;
    }
#endif
    (void)argc;(void)argv;
#ifdef SIGPIPE
    signal(SIGPIPE,SIG_IGN);
#endif
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1");
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE,"0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON,"1");
    system_init();
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER))return 1;
    app.window=SDL_CreateWindow("Remote Desktop",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,850,620,
        SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(!app.window)return 1;
    app.render=SDL_CreateRenderer(app.window,-1,SDL_RENDERER_ACCELERATED);
    if(!app.render)app.render=SDL_CreateRenderer(app.window,-1,SDL_RENDERER_SOFTWARE);
    if(!app.render||rd_identity(&app))return 1;
    if(!prepare_fonts())return 1;
    library(0);appearance(0);load_activity();load_login_policy();
    if(argc==2 && !strcmp(argv[1],"--self-test")) {
        int w=0,h=0;
        unsigned char *rgb=NULL;
        int ok=!rd_code(&app)&&system_ready(0);
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
        ok=ok&&system_displays(&app.displays)&&system_select(0)&&!system_select(RD_DISPLAY_LIMIT);
#endif
        ok=ok&&system_capture(&rgb,&w,&h)>0&&rgb&&w>0&&h>0;
        free(rgb);system_stop();
        screen(850,620);SDL_RenderPresent(app.render);
        SDL_Quit();return ok?0:1;
    }
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
    allowed_control=1;
#endif
    strcpy(app.status,"Для входящего подключения нажмите «Принять сеанс»");
#ifndef RD_PHONE_TEST
    sync_init();
    update_begin();
#endif
    while(running) {
        int w=0,h=0;
        SDL_GetRendererOutputSize(app.render,&w,&h);
        int drawable=w>0&&h>0;
        if(!drawable){w=400;h=565;}
#ifdef RD_PHONE
        int viewer=app.state==ACTIVE&&!app.hosting;
        if(!phone_layout(w,h,viewer))drawable=0;
        w=safe_layout.w;h=safe_layout.h;
#else
        float ratio=SDL_min(w/400.f,h/565.f);
        if(app.state==OFF&&desktop_index()>=0)ratio=SDL_min(w/720.f,h/620.f);
        if(ratio>1.5f&&w>=700)ratio=1.5f;
        w=(int)(w/ratio);h=(int)(h/ratio);
        if(drawable)SDL_RenderSetLogicalSize(app.render,w,h);
#endif
#ifdef RD_PHONE
        if(viewer) {
            if(drawable)phone_size(w,h);
            media_poll();movie_tick();
        }
#endif
        click=0;
        SDL_Event e;
        while(SDL_PollEvent(&e))events(e);
#ifdef __IPHONEOS__
        if(broadcasting && !broadcast_tick(&app))stop("Broadcast ended");
#endif
        if(app.link && (app.state==ENDED||rd_poll(&app)))stop("Сеанс завершён или устройство недоступно");
        check_password_login();
        Uint32 now=SDL_GetTicks();
        if(app.state==ACTIVE && app.hosting && !broadcasting && app.seq-app.ack<(unsigned)SDL_min(2,rd_pacing_window(&app.pace)) &&
           now-app.last_frame>=(unsigned)(1000/rd_pacing_fps(&app.pace,app.fps))) {
            app.last_frame=now;capture(&app);
        } else if(app.state==ACTIVE && !app.hosting && now-app.ping>=1800) {
            app.ping=now;uint64_t stamp=now;rd_send(&app,RD_MSG_PING,&stamp,8);
        }
#ifndef RD_PHONE_TEST
        int idle=app.state==OFF&&!broadcasting&&!app.link&&!app.focus&&drawable&&(pane==0||pane==8)
            &&(SDL_GetWindowFlags(app.window)&SDL_WINDOW_INPUT_FOCUS);
        probe_poll(0);
        observe_session();
        idle=idle&&!probe;
        sync_poll(idle&&pane==0);
        idle=idle&&!sync_thread;
        update_poll(idle);
        if(idle&&update_pending()&&pane==0){navigate(8);click=0;}
        if(idle&&update_restart()<0)break;
#endif
#ifdef RD_PHONE
        /* A connection or rotation may have completed while pumping events.
           Never draw even a single frame with the previous viewport. */
        if(viewer!=(app.state==ACTIVE&&!app.hosting))drawable=0;
        int rw,rh;
        if(SDL_GetRendererOutputSize(app.render,&rw,&rh)<0||rw!=safe_layout.width||rh!=safe_layout.height)drawable=0;
#endif
        if(drawable&&!(SDL_GetWindowFlags(app.window)&SDL_WINDOW_MINIMIZED)){
            screen(w,h);SDL_RenderPresent(app.render);
        }
        SDL_Delay(app.state==ACTIVE?3:12);
    }
#ifndef RD_PHONE_TEST
    probe_poll(1);
    sync_shutdown();
#endif
    stop("");SDL_DestroyRenderer(app.render);SDL_DestroyWindow(app.window);SDL_Quit();return 0;
}
