#include "portable.h"
#include <signal.h>
#include <ctype.h>
#define STB_EASY_FONT_IMPLEMENTATION
#include "stb_easy_font.h"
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
static SDL_Rect area;
static void stop(const char *text) {
#ifdef __IPHONEOS__
    if(broadcasting){broadcast_stop();broadcasting=0;}
#endif
    if(app.hosting)system_stop();
    rd_end(&app);
    SDL_DestroyTexture(app.image);app.image=NULL;
    app.access=app.hosting=app.focus=app.mouse_down=0;
    app.state=OFF;
    app.seq=app.ack=0;
    app.menu=app.switch_seq=0;
    app.displays=(rd_displays){0};
    app.frame=(SDL_Rect){0};
    memset(app.pass,0,sizeof(app.pass));
    memset(app.otp,0,sizeof(app.otp));
    SDL_StopTextInput();
    snprintf(app.status,sizeof(app.status),"%s",text);
}
static void color(unsigned rgb) {
    SDL_SetRenderDrawColor(app.render,rgb>>16,rgb>>8,rgb,255);
}
static void box(SDL_Rect r,int bg) {
    color(bg);SDL_RenderFillRect(app.render,&r);
}
static void text(SDL_Rect r,const char *label,int fg,float sz) {
    unsigned char v[32768];
    int w=stb_easy_font_width((char*)label);
    if(!w)return;
    if(w*sz>r.w-10)sz=(float)(r.w-10)/w;
    int count=stb_easy_font_print(0,0,(char*)label,NULL,v,sizeof(v));
    color(fg);
    for(int i=0;i<count;i++) {
        float a[3],b[3];
        memcpy(a,v+64*i,12);memcpy(b,v+64*i+32,12);
        SDL_FRect q={r.x+(r.w-w*sz)/2+a[0]*sz,r.y+(r.h-10*sz)/2+a[1]*sz,(b[0]-a[0])*sz,(b[1]-a[1])*sz};
        SDL_RenderFillRectF(app.render,&q);
    }
}
static int button(int x,int y,int w,const char *s,int bg) {
    SDL_Rect r={x,y,w,42};
    box(r,bg);text(r,s,0xffffff,1.58f);
    if(click&&mx>=x&&mx<x+w&&my>=y&&my<y+42){click=0;return 1;}
    return 0;
}
static void select_field(int f) {
    app.focus=f;
    if(f)SDL_StartTextInput();else SDL_StopTextInput();
}
static char *field(void) {
    return app.focus==1?app.target:app.focus==2?app.pass:app.otp;
}
static void typed(const char *s) {
    for(;*s && app.focus;s++) {
        unsigned char c=toupper((unsigned char)*s);
        if(app.focus==1 && strlen(app.target)==9 && (c=='/'||c=='\n'))app.focus=2;
        char *buf=field();
        int n=(int)strlen(buf);
        if((app.focus==2?strchr("ABCDEFGHJKLMNPQRSTUVWXYZ23456789",c)!=NULL:isdigit(c)) &&
            n<(app.focus==1?9:app.focus==2?16:6)) {buf[n]=c;buf[n+1]=0;}
    }
}
static void edit(int i,int y,const char *hint) {
    SDL_Rect r={20,y,360,42};
    if(click&&my>=y&&my<y+42){click=0;select_field(i);}
    box(r,i==app.focus?0x286add:0xd9e1eb);
    SDL_Rect inner={21,y+1,358,40};box(inner,0xffffff);
    char *value=i==1?app.target:i==2?app.pass:app.otp;
    char mask[25]="";
    if(i!=1)memset(mask,'*',strlen(value));
    text(inner,*value?(i==1?value:mask):hint,*value?0x1b2b47:0x71819a,1.65f);
}
static void input(unsigned type,int x,int y,int key) {
    if(app.state!=ACTIVE||app.hosting||!(app.access&2))return;
    uint32_t v[5]={htonl(type),htonl(x),htonl(y),htonl(key),0};
    rd_send(&app,RD_MSG_INPUT,v,20);
}
static void capture(App *a);
static void connect_now(void) {
    if(strlen(app.target)!=9||strlen(app.pass)!=16||!strcmp(app.target,app.id)) {
        strcpy(app.status,"Check the remote ID and password");return;
    }
    select_field(0);
    strcpy(app.status,"Connecting...");
    if(rd_open(&app))stop("Connection failed");
}
static void approve(int control) {
#ifdef __IPHONEOS__
    if(broadcasting) {
        if(!broadcast_allow()){stop("Broadcast unavailable");return;}
        app.access=1;app.state=ACTIVE;strcpy(app.status,"Stop here or in Control Center");
        return;
    }
#endif
    if(!system_ready(control)){stop("Screen access unavailable. Check system permissions.");return;}
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
    if(!system_displays(&app.displays)){stop("No usable display");return;}
#endif
    app.access=control?3:1;
    app.state=ACTIVE;
    unsigned char access=app.access;
    if(rd_send(&app,RD_MSG_ACCESS,&access,1))return;
    if(app.displays.count&&rd_supports_displays(&app)) {
        uint8_t list[66];
        int n=rd_displays_pack(list,&app.displays);
        if(n<0||rd_send(&app,RD_MSG_DISPLAYS,list,n)){stop("Display list unavailable");return;}
    }
    app.last=SDL_GetTicks();
    app.quality=72;app.fps=15;
}
static void screen(int w,int h) {
    int blue=0x2566cd,navy=0x142a43,red=0xc23444;
    color(0xf1f5fa);SDL_RenderClear(app.render);
    if(app.state==ACTIVE && !app.hosting) {
        box((SDL_Rect){0,0,w,h},0x101924);
        if(app.image && app.w && app.h) {
            double scale=SDL_min((double)w/app.w,(double)(h-62)/app.h);
            int sw=app.w*scale,sh=app.h*scale;
            app.frame=(SDL_Rect){(w-sw)/2,52+(h-62-sh)/2,sw,sh};
            SDL_RenderCopy(app.render,app.image,NULL,&app.frame);
        }
        if(app.displays.count>1) {
            char title[32];
            snprintf(title,sizeof(title),"Screen %u / %u",app.displays.active,app.displays.count);
            if(button(7,4,126,title,navy))app.menu=!app.menu;
        } else text((SDL_Rect){6,3,130,42},app.access&2?"Control":"View only",0xffffff,1.5);
        if(button(w-260,4,106,"Keyboard",blue)) {
            if(SDL_IsTextInputActive())SDL_StopTextInput();else SDL_StartTextInput();
        }
        if(button(w-147,4,135,"Disconnect",red))stop("Disconnected");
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
        return;
    }
    int x=(w-400)/2,y=SDL_max(0,(h-504)/2);
    area=(SDL_Rect){x,y,400,504};
    SDL_RenderSetViewport(app.render,&area);
    mx-=x;my-=y;
    box((SDL_Rect){0,0,400,504},0xffffff);
    text((SDL_Rect){16,14,368,40},"REMOTE DESKTOP",navy,2.25f);
    char id[64];
    snprintf(id,sizeof(id),"Your ID    %.3s %.3s %.3s",app.id,app.id+3,app.id+6);
    text((SDL_Rect){16,59,368,48},id,red,2.15f);
    if(app.state==OFF) {
        edit(1,124,"Remote ID");edit(2,175,"Temporary password");
        if(button(20,232,230,"Connect",blue))connect_now();
        if(button(258,232,122,"Paste",navy)) {
            char *p=SDL_GetClipboardText();
            if(p){if(!app.focus)select_field(1);typed(p);SDL_free(p);}
        }
        if(button(20,325,360,"Receive a connection",navy)) {
            select_field(0);app.hosting=1;
            strcpy(app.status,"Registering ID...");
            if(rd_code(&app))stop("Cannot create password");
#ifdef __IPHONEOS__
            else if((broadcasting=broadcast_start(&app))) {
                app.state=DIAL;app.started=SDL_GetTicks();
                strcpy(app.status,"Tap the system broadcast button above");
            }
#endif
            else if(rd_open(&app))stop("Cannot register ID");
        }
    } else if(app.state==VERIFY) {
        edit(3,128,"Authenticator code");
        if(button(20,186,360,"Verify",blue)&&strlen(app.otp)==6) {
            select_field(0);app.state=WAIT;
            rd_send(&app,RD_MSG_TOTP_CODE,app.otp,6);
            memset(app.otp,0,sizeof(app.otp));
        }
    } else if(app.state==APPROVE) {
        text((SDL_Rect){10,122,380,42},allowed_control?"Allow sharing and display switching?":"Incoming request. Allow sharing?",navy,1.6f);
        if(button(20,182,360,broadcasting?"Share entire device screen":"Share screen only",blue))approve(0);
#ifdef __ANDROID__
        if(touch_available()) {
            if(button(20,240,360,"Share screen + taps in one app",navy))approve(1);
        } else text((SDL_Rect){10,240,380,42},"Touch assistance disabled in Android",navy,1.3);
#else
        if(allowed_control && button(20,240,360,"Allow mouse and keyboard",navy))approve(1);
#endif
    } else if(app.state==ACTIVE && app.hosting) {
        char title[40]="SHARING SCREEN";
        if(app.displays.count>1)snprintf(title,sizeof(title),"SHARING SCREEN %u / %u",app.displays.active,app.displays.count);
        text((SDL_Rect){15,155,370,60},title,red,2.35f);
        text((SDL_Rect){15,215,370,60},app.access&2?"Remote input enabled":"View only",navy,1.7);
        if((app.access&2)&&button(20,295,360,"Revoke control",navy)) {
            system_release();
#ifdef __ANDROID__
            stop("Control revoked. Sharing stopped.");SDL_RenderSetViewport(app.render,NULL);return;
#endif
            app.access=1;unsigned char v=1;rd_send(&app,RD_MSG_ACCESS,&v,1);
        }
    } else if(app.hosting && app.state==DIAL) {
        char label[32];
        snprintf(label,32,"%.4s-%.4s-%.4s-%.4s",app.pass,app.pass+4,app.pass+8,app.pass+12);
        text((SDL_Rect){20,121,360,40},"Temporary password",navy,1.6);
        text((SDL_Rect){20,170,360,49},label,blue,2.15f);
    } else text((SDL_Rect){20,160,360,60},app.state==WAIT?"Waiting for owner approval":"Connecting...",navy,1.7);
    if(app.state!=OFF && button(20,375,360,app.state==ACTIVE?"End session":"Cancel",red))stop("Session closed");
    text((SDL_Rect){12,430,376,43},app.status,navy,1.43f);
    SDL_RenderSetViewport(app.render,NULL);
}
int rd_receive(App *a,int type,const unsigned char *p,unsigned n) {
    if(type==RD_MSG_DISCONNECT)return -1;
    if(!a->hosting && type==RD_MSG_HELLO && !n && a->state==WAIT)return 0;
    if(!a->hosting && type==RD_MSG_TOTP_REQUEST && a->state==WAIT && !n) {
        a->state=VERIFY;select_field(3);return 0;
    }
    if(!a->hosting && type==RD_MSG_ACCESS && n==1 && (p[0]&1) && p[0]<=31) {
        if(a->state==WAIT) {
            a->state=ACTIVE;
            unsigned char quality[]={72,15};
            rd_send(a,RD_MSG_QUALITY,quality,2);
        }
        a->access=p[0];return 0;
    }
    if(a->state!=ACTIVE)return -1;
    if(a->hosting) {
        if(type==RD_MSG_PING && n==8)return rd_send(a,RD_MSG_PONG,p,n);
        if(type==RD_MSG_ACK&&n==4) {
            uint32_t seq;memcpy(&seq,p,4);
            if(ntohl(seq)-a->ack==1 && a->ack!=a->seq) {
                a->ack++;
                if(a->ack==a->switch_seq)a->switch_seq=0;
            }
            return 0;
        }
        if(type==RD_MSG_QUALITY&&n==2 && p[0]>=20&&p[0]<=95 && p[1]>=1 && p[1]<=30) {
            a->quality=p[0];a->fps=p[1];return 0;
        }
        if(type==RD_MSG_INPUT&&n==20&&(a->access&2)&&!a->switch_seq) {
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
        if(p[0]){a->displays.active=p[0];a->frame=(SDL_Rect){0};SDL_DestroyTexture(a->image);a->image=NULL;}
        return 0;
    }
    if(type==RD_MSG_SCREEN_FRAME) {
        rd_frame_wire_info f;
        int w,h,c;
        if(rd_frame_wire_unpack(p,n,&f)||f.width>4096||f.height>4096||f.flags!=RD_FRAME_FLAG_JPEG||
           !stbi_info_from_memory(p+40,n-40,&w,&h,&c) || w!=(int)f.width || h!=(int)f.height)return -1;
        unsigned char *pixels=stbi_load_from_memory(p+40,n-40,&w,&h,&c,4);
        if(!pixels)return -1;
        if(!a->image || w!=a->w || h!=a->h) {
            SDL_DestroyTexture(a->image);
            a->image=SDL_CreateTexture(a->render,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,w,h);
            a->w=w;a->h=h;
        }
        int err=!a->image || SDL_UpdateTexture(a->image,NULL,pixels,w*4);
        stbi_image_free(pixels);
        uint32_t seq=htonl(f.frame_number);
        return err?-1:rd_send(a,RD_MSG_ACK,&seq,4);
    }
    if(type==RD_MSG_FILE_TRANSFER||type==RD_MSG_PRINT_JOB) {
        unsigned char refused=0;return rd_send(a,RD_MSG_FILE_STATE,&refused,1);
    }
    return 0;
}
typedef struct {unsigned char *p;unsigned size,capacity;int bad;} Frame;
static void write_jpg(void *ctx,void *buf,int n) {
    Frame *f=ctx;
    if(f->bad||n<0 || (unsigned)n>RD_MAX_PAYLOAD-f->size){f->bad=1;return;}
    if(f->size+n>f->capacity) {
        f->capacity=(f->size+n)*2+16384;
        unsigned char *p=realloc(f->p,f->capacity);
        if(!p){f->bad=1;return;}
        f->p=p;
    }
    memcpy(f->p+f->size,buf,n);f->size+=n;
}
static void capture(App *a) {
    int w,h;unsigned char *rgb=NULL;
    int rc=system_capture(&rgb,&w,&h);
    if(rc<0){stop("Screen capture stopped");return;}
    if(!rc||!rgb)return;
    Frame f={.size=40};
    int ok=stbi_write_jpg_to_func(write_jpg,&f,w,h,3,rgb,a->quality);
    free(rgb);
    if(!ok||f.bad||!f.p){free(f.p);stop("Cannot encode frame");return;}
    rd_frame_wire_pack(f.p,w,h,w*4,0,RD_FRAME_FLAG_JPEG,++a->seq,(uint64_t)SDL_GetTicks()*1000,f.size-40);
    rd_send(a,RD_MSG_SCREEN_FRAME,f.p,f.size);free(f.p);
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
    if(e.type==SDL_QUIT)running=0;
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
            if(k==SDLK_BACKSPACE&&app.focus) {char *f=field();if(*f)f[strlen(f)-1]=0;}
            if(k==SDLK_TAB&&app.state==OFF)select_field(app.focus==1?2:1);
            if(k==SDLK_RETURN&&app.state==OFF)connect_now();
            if(k==SDLK_ESCAPE&&app.state!=OFF)stop("Cancelled");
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
    (void)argc;(void)argv;
    signal(SIGPIPE,SIG_IGN);
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE,"0");
    system_init();
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER))return 1;
    app.window=SDL_CreateWindow("Remote Desktop",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,850,620,
        SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(!app.window)return 1;
    app.render=SDL_CreateRenderer(app.window,-1,SDL_RENDERER_ACCELERATED);
    if(!app.render)app.render=SDL_CreateRenderer(app.window,-1,SDL_RENDERER_SOFTWARE);
    if(!app.render||rd_identity(&app))return 1;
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
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1");
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
    allowed_control=1;
#endif
    strcpy(app.status,"Connections require owner approval");
    while(running) {
        int w=0,h=0;
        SDL_GetRendererOutputSize(app.render,&w,&h);
        int drawable=w>0&&h>0;
        if(!drawable){w=400;h=520;}
        float ratio=SDL_min(w/400.f,h/520.f);
        if(ratio>1.5f&&w>=700)ratio=1.5f;
        w=(int)(w/ratio);h=(int)(h/ratio);
        if(drawable)SDL_RenderSetLogicalSize(app.render,w,h);
        click=0;
        SDL_Event e;
        while(SDL_PollEvent(&e))events(e);
#ifdef __IPHONEOS__
        if(broadcasting && !broadcast_tick(&app))stop("Broadcast ended");
#endif
        if(app.link && (app.state==ENDED||rd_poll(&app)))stop("Session ended or device unavailable");
        Uint32 now=SDL_GetTicks();
        if(app.state==ACTIVE && app.hosting && !broadcasting && app.seq-app.ack<2 && now-app.last_frame>=1000/app.fps) {
            app.last_frame=now;capture(&app);
        } else if(app.state==ACTIVE && !app.hosting && now-app.ping>=1800) {
            app.ping=now;uint64_t stamp=now;rd_send(&app,RD_MSG_PING,&stamp,8);
        }
        if(drawable&&!(SDL_GetWindowFlags(app.window)&SDL_WINDOW_MINIMIZED)){
            screen(w,h);SDL_RenderPresent(app.render);
        }
        SDL_Delay(12);
    }
    stop("");SDL_DestroyRenderer(app.render);SDL_DestroyWindow(app.window);SDL_Quit();return 0;
}
