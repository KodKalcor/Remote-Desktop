#include "test_ui.h"
static void finger(Uint32 action,int id,float x,float y) {
    SDL_TouchFingerEvent e={.type=action,.fingerId=id,.x=x/ph.width,.y=y/ph.height};
    fingers(&e);
}
static int check_margins(SDL_Surface *s,int w,int h,SDL_Rect safe){
    safe_layout=make_safe_layout(w,h,safe,1);
    SDL_Rect r=safe_layout.content;
    CHECK(r.y>safe.y&&r.y+r.h<safe.y+safe.h&&r.x>=safe.x&&r.x+r.w<=safe.x+safe.w);
    /* Even a magnified solid frame may not draw under the camera, gesture
       handle, or side navigation. Check the actual renderer, not just math. */
    reset_view();ph.zoom=6;ph.ox=ph.oy=20000;
    screen(safe_layout.w,safe_layout.h);SDL_RenderPresent(app.render);
    CHECK(app.frame.x<=0&&app.frame.y<=0&&app.frame.w>=safe_layout.w&&app.frame.h>=safe_layout.h);
    Uint32 bg=SDL_MapRGBA(s->format,4,6,9,255),ink=SDL_MapRGBA(s->format,17,110,211,255);
    CHECK(!SDL_LockSurface(s));
    int colored=0;
    for(int y=0;y<h;y++){
        Uint32 *row=(Uint32 *)((Uint8*)s->pixels+y*s->pitch);
        for(int x=0;x<w;x++){
            if(y<r.y||y>=r.y+r.h||x<r.x||x>=r.x+r.w)CHECK(row[x]==bg);
            else if(row[x]==ink)colored++;
        }
    }
    SDL_UnlockSurface(s);
    CHECK(colored>r.w*r.h/2);
    int input=messages[RD_MSG_INPUT],released=messages[RD_MSG_RELEASE];
    SDL_Event e={.tfinger={.type=SDL_FINGERDOWN,.fingerId=9,.x=.5f,.y=.001f}};
    events(e);e.type=SDL_FINGERUP;events(e);
    CHECK(!ph.fingers[0].down&&messages[RD_MSG_INPUT]==input);
    e.type=SDL_FINGERDOWN;e.tfinger.y=.5f;events(e);CHECK(ph.fingers[0].down);
    e.type=SDL_FINGERUP;e.tfinger.y=.999f;events(e);
    CHECK(!ph.fingers[0].down&&messages[RD_MSG_INPUT]==input&&messages[RD_MSG_RELEASE]==released+1);
    e.type=SDL_FINGERDOWN;e.tfinger.y=.5f;events(e);
    e.type=SDL_FINGERMOTION;e.tfinger.x=.61f;events(e);CHECK(ph.dragging);
    e.tfinger.y=0;events(e);
    CHECK(!ph.dragging&&!ph.fingers[0].down&&messages[RD_MSG_RELEASE]==released+2);
    e.type=SDL_FINGERUP;e.tfinger.y=.5f;input=messages[RD_MSG_INPUT];events(e);
    CHECK(messages[RD_MSG_INPUT]==input);
    return 0;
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
    CHECK(portrait.content.y>186&&portrait.w==400&&portrait.h>750);
    portrait.window_w=402;portrait.window_h=874; /* UIKit points, 3x backing */
    SDL_Event point={.type=SDL_MOUSEBUTTONDOWN};
    point.button.x=30;point.button.y=28;
    CHECK(!content_event(&portrait,&point));
    point.button.y=(portrait.content.y+95)/3;
    CHECK(content_event(&portrait,&point)&&point.button.x==29&&abs(point.button.y-31)<=1);
    SafeLayout landscape=make_safe_layout(2622,1206,(SDL_Rect){186,0,2250,1143},1);
    CHECK(landscape.h==420&&landscape.content.x>=186&&landscape.w>820);
    point.type=SDL_FINGERDOWN;point.tfinger.x=.01f;point.tfinger.y=.5f;
    CHECK(!content_event(&landscape,&point));
    point.tfinger.x=.5f;point.tfinger.y=(landscape.content.y+.5f*landscape.content.h)/landscape.height;
    CHECK(content_event(&landscape,&point)&&fabs(point.tfinger.x-.5f)<.002f&&fabs(point.tfinger.y-.5f)<.002f);
    point.type=SDL_FINGERUP;point.tfinger.x=1;point.tfinger.y=1;
    CHECK(!content_event(&landscape,&point));
    SafeLayout pending=make_safe_layout(1080,2250,(SDL_Rect){0},1);
    CHECK(!pending.w&&!content_event(&pending,&point));
    safe_layout=make_safe_layout(1080,2250,(SDL_Rect){0,98,1080,2090},0);
    app.state=OFF;click=1;mx=29;my=31;screen(safe_layout.w,safe_layout.h);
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
    CHECK(app.frame.x==0&&app.frame.y==329&&app.frame.w==432&&app.frame.h==243);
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
    touch_start(215,450);touch_end(215,450);
    CHECK(last_action==2&&last_button==0&&last_x>32500&&last_x<33000);
    touch_start(212,453);ph.press_at-=550;touch_end(212,453);CHECK(last_button==1);
    touch_start(120,463);touch_move(165,507);CHECK(ph.dragging);touch_end(165,507);CHECK(!ph.dragging);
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
    CHECK(!SDL_RenderSetLogicalSize(app.render,0,0));
    Uint32 solid[64*36];
    for(int i=0;i<64*36;i++)solid[i]=SDL_MapRGBA(s->format,17,110,211,255);
    app.image=SDL_CreateTexture(app.render,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,64,36);
    CHECK(app.image&&!SDL_UpdateTexture(app.image,NULL,solid,64*4));
    app.access=27;ph.mode=1;ph.notice_until=0;
    CHECK(!check_margins(s,1080,2250,(SDL_Rect){0,109,1080,2023}));
    CHECK(!check_margins(s,1080,505,(SDL_Rect){93,0,954,449}));
    CHECK(!check_margins(s,987,461,(SDL_Rect){0,0,941,461}));
    CHECK(!check_margins(s,720,1280,(SDL_Rect){0,0,720,1280}));
    SDL_DestroyTexture(app.image);app.image=NULL;phone_stop();SDL_DestroyRenderer(app.render);SDL_FreeSurface(s);SDL_Quit();
    puts("Mobile wheel, keyboard, monitors, gestures, zoom, chat and revocation passed");
    return 0;
}
