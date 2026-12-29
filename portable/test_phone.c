/* Run the outgoing session on an offscreen surface. No live desktop or sockets. */
#define RD_PHONE_TEST 1
#define SDL_MAIN_HANDLED
#include "portable.h"
static char *fake_profile(const char *org,const char *appname){(void)org;(void)appname;return NULL;}
#define SDL_GetPrefPath fake_profile
#define main unused_phone_entry
#include "app.c"
#undef main
#define CHECK(test) do{if(!(test)){fprintf(stderr,"Phone test failed on line %d: %s\n",__LINE__,#test);return 1;}}while(0)
static int messages[256],last_action,last_x,last_y,last_button,last_key,selected;
static int fake_display;
int rd_open(App *a){return -1;}
int rd_poll(App *a){return 0;}
void rd_end(App *a){}
int rd_supports_displays(App *a){return 0;}
int rd_code(App *a){return 0;}
int rd_identity(App *a){return 0;}
int system_ready(int c){return fake_display;}
int system_displays(rd_displays *s){s->count=s->active=1;return fake_display;}
int system_select(unsigned i){return 0;}
int system_has_control(void){return fake_display;}
int system_capture(unsigned char **out,int *w,int *h){return 0;}
void system_input(const uint32_t v[5]){}
void system_release(void){}
void system_stop(void){}
void system_init(void){}
int phone_document(int op,const char *path,const char *name,char result[256]){return 0;}
int rd_send(App *a,int type,const void *p,unsigned n){
    if(type==RD_MSG_SWITCH_LOGIN&&(n||p))return -1;
    if(type==RD_MSG_INPUT&&n==20){
        uint32_t words[5];memcpy(words,p,20);
        last_action=ntohl(words[0]);last_x=ntohl(words[1]);last_y=ntohl(words[2]);last_button=ntohl(words[3]);
        if(last_action==4)last_key=last_x;
    }
    if(type==RD_MSG_SELECT_DISPLAY&&n==1)selected=*(const unsigned char*)p;
    messages[type]++;return 0;
}
static void finger(Uint32 action,int id,float x,float y) {
    SDL_TouchFingerEvent e={.type=action,.fingerId=id,.x=x/ph.width,.y=y/ph.height};
    fingers(&e);
}
int main(void){
    if(SDL_Init(SDL_INIT_TIMER|SDL_INIT_VIDEO))return 1;
    SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,1080,2250,32,SDL_PIXELFORMAT_RGBA32);
    CHECK(s&&(app.render=SDL_CreateSoftwareRenderer(s))&&prepare_fonts());
    const char *check="«·»×—…←→";
    for(int i=0;i<8;i++){
        int id=symbol(&check);
        CHECK(id>=192&&id<208&&glyph[id].xadvance>0&&glyph[id].x1>glyph[id].x0);
    }
    CHECK(!*check);
    SafeLayout portrait=make_safe_layout(1206,2622,(SDL_Rect){0,186,1206,2334},0);
    CHECK(portrait.content.y>=61&&portrait.content.w==400&&portrait.content.h>770);
    SDL_Event point={.type=SDL_MOUSEBUTTONDOWN};
    point.button.x=29;point.button.y=28;
    CHECK(!content_event(&portrait,&point));
    point.button.y=portrait.content.y+31;
    CHECK(content_event(&portrait,&point)&&point.button.x==29&&point.button.y==31);
    SafeLayout landscape=make_safe_layout(2622,1206,(SDL_Rect){186,0,2250,1143},1);
    CHECK(landscape.content.h==420&&landscape.content.x>=68&&landscape.content.w>820);
    point.type=SDL_FINGERDOWN;point.tfinger.x=.01f;point.tfinger.y=.5f;
    CHECK(!content_event(&landscape,&point));
    point.tfinger.x=.5f;point.tfinger.y=.5f*landscape.content.h/landscape.height;
    CHECK(content_event(&landscape,&point)&&fabs(point.tfinger.x-.5f)<.002f&&fabs(point.tfinger.y-.5f)<.002f);
    point.type=SDL_FINGERUP;point.tfinger.x=1;point.tfinger.y=1;
    CHECK(content_event(&landscape,&point));
    safe_layout=portrait;
    SDL_RenderSetLogicalSize(app.render,portrait.width,portrait.height);
    app.state=OFF;click=1;mx=29;my=31;screen(portrait.content.w,portrait.content.h);
    CHECK(pane==1);
    navigate(0);click=slide_from=0;safe_layout=(SafeLayout){0};
    SDL_RenderSetLogicalSize(app.render,432,900);
    /* ID stays live until a valid password is submitted. The switch
       message has no payload, not even a partial password. */
    strcpy(app.target,"157236140");
    strcpy(app.comparison,"1234 5678");
    app.state=WAIT;app.method=RD_REQUEST;app.can_switch=1;
    click=1;mx=78;my=274;screen(432,900);
    CHECK(app.focus==2);
    typed("Пароль7");connect_now();
    CHECK(!app.switch_pending&&app.state==WAIT&&!messages[RD_MSG_SWITCH_LOGIN]);
    typed("8");
    CHECK(!strcmp(app.pass,"Пароль78"));
    click=1;mx=128;my=333;screen(432,900);
    CHECK(app.switch_pending&&!app.focus&&app.personal&&messages[RD_MSG_SWITCH_LOGIN]==1&&!app.access);
    connect_now();CHECK(messages[RD_MSG_SWITCH_LOGIN]==1);
    CHECK(!rd_receive(&app,RD_MSG_TOTP_REQUEST,NULL,0)&&app.state==VERIFY&&!*app.pass&&!app.can_switch);
    CHECK(rd_receive(&app,RD_MSG_ACCESS,(unsigned char[]){3},1)!=0&&!app.access);
    stop("");
    app.state=WAIT;app.method=RD_REQUEST;app.can_switch=1;select_field(2);
    typed("abcd-efgh-2345-6789");connect_now();
    CHECK(!app.personal&&app.switch_pending&&messages[RD_MSG_SWITCH_LOGIN]==2);
    stop("");CHECK(!*app.pass&&!app.focus&&!app.switch_pending);
    app.hosting=fake_display=1;app.state=APPROVE;app.method=RD_REQUEST;
    CHECK(rd_receive(&app,RD_MSG_PASSWORD_LOGIN,NULL,0)!=0);
    app.password_login=1;
    check_password_login();CHECK(app.state==APPROVE&&!app.access);
    app.method=RD_PERSONAL;confirm_password=1;
    check_password_login();CHECK(app.state==APPROVE&&!app.access);
    confirm_password=0;check_password_login();
    CHECK(app.state==ACTIVE&&app.access==3&&messages[RD_MSG_ACCESS]==1);
    stop("");
    app.hosting=1;app.state=APPROVE;app.method=RD_TEMPORARY;app.password_login=1;
    check_password_login();
    CHECK(app.state==ACTIVE&&app.access==3&&messages[RD_MSG_ACCESS]==2);
    stop("");fake_display=0;click=0;
    book.history=0;app.state=WAIT;app.method=RD_REQUEST;app.can_switch=1;select_field(2);
    typed("unfinished");
    const unsigned char full=27;
    CHECK(!rd_receive(&app,RD_MSG_ACCESS,&full,1)&&app.state==ACTIVE&&!app.focus&&!*app.pass);
    CHECK(ph.sound&&messages[RD_MSG_SOUND_REQUEST]==1);
    toggle_pc_audio();CHECK(!ph.sound&&(book.touch_prefs&MUTE_PC_AUDIO));
    save_input();CHECK(book.touch_prefs&MUTE_PC_AUDIO);
    stop("");app.state=WAIT;
    CHECK(!rd_receive(&app,RD_MSG_ACCESS,&full,1)&&!ph.sound);
    toggle_pc_audio();CHECK(ph.sound&&!(book.touch_prefs&MUTE_PC_AUDIO));
    stop("");book.history=1;book.touch_prefs=0;memset(messages,0,sizeof(messages));
    puts("Mobile ID, 8-character password, switch, TOTP, host approval and owner restrictions passed");
    video_stats=(Playback){.start=1000,.frames=48,.bytes=250000};
    measure(3000);CHECK(video_stats.fps==24&&video_stats.kbps==1000);
    measure(3999);CHECK(video_stats.fps==24);
    measure(4000);CHECK(!video_stats.fps&&!video_stats.kbps);
    app.state=OFF;pane=2;click=1;mx=216;my=458;screen(432,900);
    CHECK(night&&PAPER!=0xffffff&&INK==0xf3f7ff);
    click=1;mx=216;my=458;screen(432,900);
    CHECK(!night&&PAPER==0xffffff);
    click=0;navigate(9);select_field(8);
    typed("https://cloud.example.org/data/");select_field(9);typed("Профиль");
    select_field(10);typed("app secret");
    CHECK(rd_dav_valid(&draft_dav));
    screen(432,900);
    char many[1500];memset(many,'x',sizeof(many)-1);many[sizeof(many)-1]=0;
    select_field(8);typed(many);CHECK(strlen(draft_dav.folder)==1023);
    select_field(9);typed(many);CHECK(strlen(draft_dav.user)<=191);
    select_field(10);typed(many);CHECK(strlen(draft_dav.secret)==255);
    navigate(0);CHECK(!*draft_dav.secret&&!*draft_dav.folder&&!app.focus);
    strcpy(app.target,"157236140");
    CHECK(remember(3)==0&&catalog.used==1&&catalog.history[0].access==3);
    finish_visit();
    edit_contact(&book.people[0],"Мак","Работа",1,0);
    navigate(11);slide_from=0;mx=184;my=159;click=1;screen(432,900);
    CHECK(!pane&&!strcmp(filter_group,"Работа"));
    navigate(10);slide_from=0;mx=184;my=159;click=1;app.target[0]=0;screen(432,900);
    CHECK(!pane&&!strcmp(app.target,"157236140")&&app.state==OFF);
    clear_visits();CHECK(!catalog.used&&!book.people[0].visit&&book.people[0].star);
    book.history=0;CHECK(!remember(1)&&!here.when);book.history=1;
    for(int i=0;i<140;i++)activity_note(RD_EVENT_END);
    CHECK(activity.count==RD_EVENT_LIMIT&&rd_activity_valid(&activity));
    book.history=0;activity_note(RD_EVENT_DENIED);book.history=1;
    CHECK(activity.events[0].kind==RD_EVENT_END);
    navigate(12);click=0;measured=1;latency.ms[0]=20;latency.ms[1]=-1;screen(432,900);
    clear_activity();CHECK(!activity.count);
    filter_group[0]=app.target[0]=0;
    pane=0;click=0;app.window=NULL;app.image=logo;app.w=1920;app.h=1080;app.phone_protocol=1;
    app.state=ACTIVE;app.access=27;app.displays.count=3;app.displays.active=2;
    book.touch_prefs=8;phone_begin(1);screen(432,900);
    CHECK(app.frame.x==0&&app.frame.y==0&&app.frame.w==432&&app.frame.h==243);
    finger(SDL_FINGERDOWN,1,ph.cx,ph.cy);
    finger(SDL_FINGERUP,1,ph.cx,ph.cy);
    CHECK(ph.opened&&!messages[RD_MSG_INPUT]);
    for(int i=1;i<=7;i++){
        float a=(i-.5f)*3.14159265f/7-1.57079633f;
        CHECK(sector_at(ph.cx-cosf(a)*110,ph.cy+sinf(a)*110)==i);
    }
    choose_sector(INPUTS);screen(432,900);CHECK(sectors()==6);
    /* Gaps used to expose black or white desktop pixels at sector joins. */
    for(int radius=240;radius<=720;radius+=60){
        WheelStyle style={.radius=radius,.count=6};
        for(int i=0;i<13;i++)style.paint[i]=0x187ab1;
        for(int y=-radius;y<radius;y++)for(int x=1;x<radius;x++){
            float r=distance_of(x+.5f,y+.5f);
            if(r<=radius*.255f+3||r>radius-1)continue;
            unsigned color=wheel_pixel(&style,x+.5f,y+.5f);
            CHECK((color>>24)==255&&(color&255)>=0xb0);
        }
    }
    choose_sector(10);CHECK(ph.keyboard==FUNCTION_KEYS);
    tap_key(112);CHECK(last_key==112);
    keypad(CLOSE_KEYS);choose_sector(SCREENS);screen(432,900);
    CHECK(which_screen(1)==1&&which_screen(3)==3);
    choose_sector(13);CHECK(ph.pending==3&&selected==3&&!can_drive());
    ph.pending=0;ph.mode=1;
    touch_start(215,121);touch_end(215,121);
    CHECK(last_action==2&&last_button==0&&last_x>32500&&last_x<33000);
    touch_start(212,124);ph.press_at-=550;touch_end(212,124);CHECK(last_button==1);
    touch_start(120,134);touch_move(165,178);CHECK(ph.dragging);touch_end(165,178);CHECK(!ph.dragging);
    ph.mode=0;ph.tap_at=0;
    touch_start(85,680);touch_move(121,700);touch_end(121,700);CHECK(last_action==0);
    int before=messages[RD_MSG_INPUT];
    finger(SDL_FINGERDOWN,1,100,150);finger(SDL_FINGERDOWN,2,260,150);
    finger(SDL_FINGERMOTION,2,360,150);
    finger(SDL_FINGERUP,1,100,150);finger(SDL_FINGERUP,2,360,150);
    CHECK(ph.zoom>1.3f&&messages[RD_MSG_INPUT]==before);
    reset_view();layout_frame();
    type_text("Привет");CHECK(messages[RD_MSG_TYPE_TEXT]==1);
    unsigned char view=1;
    CHECK(!rd_receive(&app,RD_MSG_ACCESS,&view,1)&&!can_drive());
    type_text("test");touch_start(105,96);touch_end(105,96);
    CHECK(messages[RD_MSG_TYPE_TEXT]==1&&messages[RD_MSG_INPUT]==before);
    CHECK(!safe_name("../note")&&safe_name("note.txt"));
    CHECK(!rd_receive(&app,RD_MSG_CHAT,(const unsigned char*)"hello",5)&&ph.unread==1);
    for(night=0;night<2;night++)for(int i=SETTINGS;i<=LEAVE;i++){panel(i);screen(432,900);}
    night=0;
    panel(BASE);screen(900,432);CHECK(ph.outer*2<=ph.bottom);
    app.image=NULL;phone_stop();SDL_DestroyRenderer(app.render);SDL_FreeSurface(s);SDL_Quit();
    puts("Mobile wheel, keyboard, monitors, gestures, zoom, chat and revocation passed");
    return 0;
}
