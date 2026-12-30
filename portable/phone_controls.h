/* Wheel sectors are numbered from top to bottom on both edges. */
static const char *const main_names[]={"Меню","Настройки сеанса","Ввод","Мониторы","Файлы и текст","Чат","Действия","Закрыть сеанс"};
static const char *const input_names[]={"Клавиши F1 - F12","Ввести строку","Клавиатура","Прямая мышь","Сенсорная панель","Жесты"};
static const char *const action_names[]={"Снимок экрана","Отправить файл","Принять файл","Сведения о сеансе","Права доступа","Сочетания клавиш","Показать весь экран","Следовать за курсором","Звук ПК","Запись сеанса"};
static const int mod_keys[]={17,16,18,91};
static const char *const key_labels[]={
    "Esc","F1","F2","F3","F4","F5","F6","Bksp","PrtSc",
    "Tab","F7","F8","F9","F10","F11","F12","Enter","ScrLk",
    "Shift","AltGr","Ins","Home","PgUp","Up","End","Del","Brk",
    "Ctrl","Win","Alt","Space","PgDn","Left","Down","Right","Num"
};
static const int fn_keys[]={
    27,112,113,114,115,116,117,8,44,9,118,119,120,121,122,123,13,145,
    16,165,45,36,33,38,35,46,19,17,91,18,32,34,37,40,39,144
};
static void key_event(int code,int down) {
    if(!can_drive())return;
    int extended=(code>=33&&code<=40)||code==45||code==46||code==91||code==165||code==44||code==144;
    input(down?4:5,code,extended,0);
}
static void tap_key(int code) {
    if(!can_drive())return;
    for(int i=0;i<4;i++)if(ph.mods&(1<<i))key_event(mod_keys[i],1);
    key_event(code,1);key_event(code,0);
    for(int i=3;i>=0;i--)if(ph.mods&(1<<i))key_event(mod_keys[i],0);
    ph.mods=0;
}
static void type_text(const char *s) {
    if(!can_drive()||!*s)return;
    if(ph.mods&&s[0]&&!s[1]&&isalnum((unsigned char)s[0])){
        tap_key(toupper((unsigned char)*s));return;
    }
    if(app.phone_protocol){
        if(strlen(s)<=1024)rd_send(&app,RD_MSG_TYPE_TEXT,s,(unsigned)strlen(s));
        return;
    }
    for(const unsigned char *p=(const unsigned char*)s;*p;p++){
        if(!isalnum(*p)&&*p!=' '){tip("Для ввода текста обновите Windows-клиент");return;}
    }
    for(const unsigned char *p=(const unsigned char*)s;*p;p++){
        if(isupper(*p))ph.mods|=2;
        tap_key(toupper(*p));
    }
}
static void send_line(void) {
    size_t n=strlen(ph.line);if(!n)return;
    if(ph.keyboard==CHAT_KEYS) {
        if(!rd_send(&app,RD_MSG_CHAT,ph.line,(unsigned)n))add_line(ph.line,n,1);
    } else type_text(ph.line);
    memset(ph.line,0,sizeof(ph.line));
}
static int sectors(void) {
    if(ph.branch==INPUTS)return 6;
    if(ph.branch==ACTIONS)return 10;
    if(ph.branch==SCREENS)return 1+SDL_min(6,app.displays.count-ph.monitor_page)+(app.displays.count>6);
    return 0;
}
static int which_screen(int index) {
    return index==0?0:ph.monitor_page+index>app.displays.count||index>6?-1:ph.monitor_page+index;
}
static const char *sector_name(int code) {
    if(code>=1&&code<=7)return main_names[code];
    int i=code-10;
    if(i<0||i>=sectors())return "";
    if(ph.branch==INPUTS)return input_names[i];
    if(ph.branch==ACTIONS)return i==9&&clip.movie?"Остановить запись":action_names[i];
    static char name[90];
    int screen=which_screen(i);
    if(!screen)return "Вписать экран";
    if(screen<0)return "Ещё мониторы";
    snprintf(name,sizeof(name),"Монитор %d   %u x %u",screen,app.displays.width[screen-1],app.displays.height[screen-1]);
    return name;
}
static int enabled_sector(int code) {
    if(code<10)return 1;
    if(ph.branch==INPUTS)return code==15||can_drive();
    if(ph.branch!=ACTIONS)return 1;
    switch(code-10) {
    case 0:return app.image&&!clip.movie&&!transfer.state;
    case 1:return (app.access&8)&&!transfer.state&&!clip.movie;
    case 2:return transfer.state==OFFERED;
    case 5:return can_drive();
    case 8:return !!(app.access&16);
    case 9:return clip.movie||(!transfer.state&&app.image);
    default:return 1;
    }
}
static void choose_sector(int code) {
    ph.last_menu=SDL_GetTicks();
    if(code==INPUTS||code==SCREENS||code==ACTIONS){
        ph.branch=code;ph.monitor_page=0;ph.hover=0;ph.opened=1;
        return;
    }
    if(!enabled_sector(code)){
        tip(ph.branch==ACTIONS&&code==12?"На ПК нужно предложить файл":"Недоступно при текущих разрешениях");
        return;
    }
    int branch=ph.branch;
    ph.opened=ph.branch=ph.hover=0;
    if(code==TOOLS)panel(SETTINGS);
    else if(code==DOCUMENTS)panel(FILES);
    else if(code==MESSAGES)panel(CHAT);
    else if(code==HANGUP)panel(LEAVE);
    else if(code>=10&&branch==INPUTS) {
        if(code<=12)keypad(code==10?FUNCTION_KEYS:code==11?LINE_KEYS:SOFT_KEYS);
        else if(code==15){ph.step=0;panel(WALK);}
        else {ph.mode=code==13;save_input();tip("%s",input_names[code-10]);}
    } else if(code>=10&&branch==SCREENS) {
        int screen=which_screen(code-10);
        if(screen<0){
            ph.monitor_page+=6;if(ph.monitor_page>=app.displays.count)ph.monitor_page=0;
            ph.opened=1;ph.branch=SCREENS;
        } else if(!screen){reset_view();layout_frame();}
        else if(screen!=app.displays.active&&!ph.pending){
            all_up();unsigned char id=screen;
            if(clip.movie)finish_movie();
            ph.pending=screen;ph.requested=SDL_GetTicks();
            rd_send(&app,RD_MSG_SELECT_DISPLAY,&id,1);tip("Переключение экрана");
        }
    } else if(code>=10&&branch==ACTIONS) {
        switch(code-10){
        case 0:media_capture(0);break;
        case 1:keypad(CLOSE_KEYS);media_pick();break;
        case 2:panel(ACCEPT);break;
        case 3:panel(DETAILS);break;
        case 4:panel(RIGHTS);break;
        case 5:keypad(FUNCTION_KEYS);break;
        case 6:reset_view();layout_frame();break;
        case 7:ph.follow=!ph.follow;tip(ph.follow?"Следовать за курсором":"Свободное перемещение");break;
        case 8:toggle_pc_audio();break;
        case 9:media_capture(1);break;
        }
    }
}
static void phone_size(int w,int h) {
    int soft=ph.keyboard>=SOFT_KEYS;
    if(!soft)ph.stack=0;
    else if(!ph.stack||SDL_GetTicks()-ph.stamp>=125){
        int area=phone_document(KEYBOARD_HEIGHT,NULL,NULL,NULL);
        ph.stack=area<0?0:area?SDL_min(h*2/3,h*area/1000):(h>w?h*4/10:h/2);
        ph.stamp=SDL_GetTicks();
    }
    ph.width=w;ph.height=h;
    int kb=ph.keyboard==FUNCTION_KEYS?198:ph.stack;
    ph.bottom=SDL_max(135,h-kb-(ph.keyboard?52:0));
    if(ph.keyboard==LINE_KEYS||ph.keyboard==CHAT_KEYS)ph.bottom=SDL_max(135,ph.bottom-46);
    ph.outer=SDL_min(SDL_min(267.f,w*.66f),ph.bottom*.488f);
    ph.inner=ph.outer*.636f;ph.hub=ph.outer*.255f;
    ph.cx=ph.left?30:w-30;
    ph.cy=SDL_clamp(ph.anchor*ph.bottom,ph.outer,ph.bottom-ph.outer);
    layout_frame();
}
static float distance_of(float x,float y){return sqrtf(x*x+y*y);}
static int on_hub(float x,float y) {return distance_of(x-ph.cx,y-ph.cy)<(ph.opened?ph.hub:36);}
static int sector_at(float x,float y) {
    float dx=(ph.cx-x)*(ph.left?-1:1),dy=y-ph.cy,r=distance_of(dx,dy);
    if(dx<0||r<ph.hub||r>ph.outer)return 0;
    int outer=r>ph.inner,count=outer?sectors():7;
    if(!count)return 0;
    float t=.5f+atan2f(dy,dx)/3.14159265f;
    return (outer?10:1)+SDL_clamp((int)(t*count),0,count-1);
}
static void mouse(int action,int button) {
    if(!can_drive())return;
    ph.last_move=SDL_GetTicks();ph.cursor=1;
    input(action,(int)roundf(ph.pointer_x*65535),(int)roundf(ph.pointer_y*65535),button);
}
static void move_cursor(float x,float y,int direct) {
    if(!can_drive()||!app.frame.w||!app.frame.h)return;
    if(direct) {
        ph.pointer_x=SDL_clamp((x-app.frame.x)/SDL_max(1,app.frame.w-1),0.f,1.f);
        ph.pointer_y=SDL_clamp((y-app.frame.y)/SDL_max(1,app.frame.h-1),0.f,1.f);
    } else {
        float speed=SDL_clamp(.5f+distance_of(x,y)*.054f,.55f,1.7f);
        ph.pointer_x=SDL_clamp(ph.pointer_x+x*speed/app.frame.w,0.f,1.f);
        ph.pointer_y=SDL_clamp(ph.pointer_y+y*speed/app.frame.h,0.f,1.f);
    }
    mouse(0,0);follow_pointer();
}
static void wheel_delta(int steps) {
    if(!steps||!can_drive())return;
    uint32_t v[5]={htonl(3),htonl((int)(ph.pointer_x*65535)),htonl((int)(ph.pointer_y*65535)),0,
        htonl(SDL_clamp(steps,-10,10)*120)};
    rd_send(&app,RD_MSG_INPUT,v,20);
}
static void touch_start(float x,float y) {
    Uint32 now=SDL_GetTicks();
    ph.start_x=ph.prev_x=x;ph.start_y=ph.prev_y=y;ph.press_at=now;
    ph.moved=ph.second=ph.hot=0;
    if(ph.panel||y>=ph.bottom) {ph.gesture=OVERLAY;return;}
    if(on_hub(x,y)){
        all_up();
        if(ph.hub_at&&now-ph.hub_at<360){
            ph.gesture=MOVE_WHEEL;ph.opened=0;ph.hub_at=0;
        }else {
            ph.hub_at=now;ph.gesture=WHEEL;ph.moving=ph.opened;ph.opened=1;
        }
        ph.last_menu=now;ph.hover=0;ph.branch=0;
        return;
    }
    if(ph.opened) {
        ph.gesture=WHEEL;ph.hover=sector_at(x,y);ph.moving=0;ph.last_menu=now;
        if(!ph.hover){ph.opened=0;ph.gesture=BLOCKED;}
        return;
    }
    if(!app.image||ph.pending){ph.gesture=BLOCKED;return;}
    ph.gesture=SURFACE;
    ph.second=ph.tap_at&&now-ph.tap_at<320&&distance_of(x-ph.tap_x,y-ph.tap_y)<32;
    ph.tap_at=0;
    if(ph.mode&&!SDL_PointInRect((&(SDL_Point){(int)x,(int)y}),&app.frame))ph.gesture=BLOCKED;
}
static void touch_move(float x,float y) {
    float dx=x-ph.prev_x,dy=y-ph.prev_y;
    ph.prev_x=x;ph.prev_y=y;
    if(distance_of(ph.start_x-x,ph.start_y-y)>7)ph.moved=1;
    if(ph.gesture==MOVE_WHEEL&&ph.moved) {
        ph.left=x<ph.width/2;ph.anchor=SDL_clamp(y/ph.bottom,.04f,.96f);ph.last_menu=SDL_GetTicks();return;
    }
    if(ph.gesture==WHEEL) {
        ph.hover=sector_at(x,y);
        if(ph.hover==SCREENS||ph.hover==ACTIONS||ph.hover==INPUTS) {
            if(ph.branch!=ph.hover)ph.monitor_page=0;
            ph.branch=ph.hover;
        }
        ph.last_menu=SDL_GetTicks();return;
    }
    if(ph.gesture==OVERLAY&&ph.panel==CHAT&&ph.moved){
        ph.chat_offset=SDL_clamp(ph.chat_offset+(int)dy,0,ph.scroll);return;
    }
    if(ph.gesture!=SURFACE||!ph.moved)return;
    if(!can_drive()){magnify(1,x,y,dx,dy);return;}
    if(!ph.dragging&&(ph.second||ph.mode)){
        if(ph.mode)move_cursor(ph.start_x,ph.start_y,1);
        mouse(1,0);ph.dragging=1;
    }
    if(ph.mode)move_cursor(x,y,1);
    else move_cursor(dx,dy,0);
}
static void touch_end(float x,float y) {
    Uint32 now=SDL_GetTicks();
    if(ph.gesture==OVERLAY&&!ph.moved){ph.overlay=1;mx=(int)x;my=(int)y;}
    if(ph.gesture==MOVE_WHEEL){if(ph.moved)save_input();else ph.opened=0;}
    if(ph.gesture==WHEEL) {
        int code=sector_at(x,y);
        if(code)choose_sector(code);
        else if(!on_hub(x,y)||ph.moving)ph.opened=0;
        ph.hover=0;ph.last_menu=now;
    }
    if(ph.gesture==SURFACE) {
        if(ph.dragging){mouse(2,0);ph.dragging=0;}
        else if(!ph.moved&&can_drive()){
            if(ph.mode)move_cursor(x,y,1);
            int right=now-ph.press_at>=480;
            mouse(1,right);mouse(2,right);
            if(!right){ph.tap_at=now;ph.tap_x=x;ph.tap_y=y;}
        }
    }
    ph.gesture=NONE;
}
static void fingers(const SDL_TouchFingerEvent *f) {
    ContactPoint *a=ph.fingers,*b=a+1;
    float x=f->x*ph.width,y=f->y*ph.height;
    if(f->type==SDL_FINGERDOWN) {
        if(!a->down&&!b->down) {
            *a=(ContactPoint){f->fingerId,x,y,1};touch_start(x,y);return;
        }
        if(!a->down||b->down||a->id==f->fingerId)return;
        *b=(ContactPoint){f->fingerId,x,y,1};
        if(ph.gesture!=SURFACE){ph.gesture=BLOCKED;return;}
        all_up();ph.gesture=PAIR;ph.scroll_delta=0;
        ph.span=ph.initial_span=SDL_max(1.f,distance_of(a->x-x,a->y-y));
        ph.prev_x=(a->x+x)*.5f;ph.prev_y=(a->y+y)*.5f;ph.hot=0;return;
    }
    ContactPoint *pt=a->down&&a->id==f->fingerId?a:b->down&&b->id==f->fingerId?b:NULL;
    if(!pt)return;
    pt->x=x;pt->y=y;
    if(f->type==SDL_FINGERUP){
        pt->down=0;
        if(ph.gesture==PAIR)ph.gesture=BLOCKED;
        if(!a->down&&!b->down)touch_end(x,y);
    } else if(ph.gesture==PAIR) {
        float span=SDL_max(1.f,distance_of(a->x-b->x,a->y-b->y));
        float cx=(a->x+b->x)*.5f,cy=(a->y+b->y)*.5f;
        float dx=cx-ph.prev_x,dy=cy-ph.prev_y;
        if(fabsf(span-ph.initial_span)>12)ph.hot=1;
        if(ph.hot||ph.zoom>1.01f) {
            magnify(ph.hot?span/ph.span:1,ph.prev_x,ph.prev_y,dx,dy);
        } else if(can_drive()){
            ph.scroll_delta+=dy;
            int units=(int)(ph.scroll_delta/20);
            if(units){wheel_delta(units);ph.scroll_delta-=units*20;}
        }
        ph.span=span;ph.prev_x=cx;ph.prev_y=cy;
    } else if(pt==a)touch_move(x,y);
}
static void phone_back(void) {
    if(ph.opened){ph.opened=ph.branch=0;return;}
    if(ph.panel==WALK){save_input();panel(BASE);return;}
    if(ph.panel==CHAT){panel(BASE);return;}
    if(ph.keyboard){keypad(CLOSE_KEYS);return;}
    if(ph.panel==POINTER||ph.panel==DISPLAY||ph.panel==SOUND)panel(SETTINGS);
    else if(ph.panel==ACCEPT||ph.panel==PASTE)panel(FILES);
    else panel(ph.panel?BASE:LEAVE);
}
static void cancel_contacts(void){
    all_up();
    ph.gesture=BLOCKED;ph.overlay=ph.hover=ph.tap_at=0;
    memset(ph.fingers,0,sizeof(ph.fingers));
}
static void phone_events(SDL_Event e) {
    if(e.type==SDL_WINDOWEVENT&&(e.window.event==SDL_WINDOWEVENT_FOCUS_LOST||
       e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED)){
        cancel_contacts();return;
    }
    if(e.type==SDL_FINGERDOWN||e.type==SDL_FINGERUP||e.type==SDL_FINGERMOTION){fingers(&e.tfinger);return;}
    if(e.type==SDL_MOUSEWHEEL&&e.wheel.which!=SDL_TOUCH_MOUSEID&&!ph.opened&&!ph.panel)wheel_delta(e.wheel.y);
    if(e.type==SDL_MOUSEBUTTONDOWN||e.type==SDL_MOUSEBUTTONUP||e.type==SDL_MOUSEMOTION){
        int motion=e.type==SDL_MOUSEMOTION;
        if((motion?e.motion.which:e.button.which)==SDL_TOUCH_MOUSEID)return;
        int x=motion?e.motion.x:e.button.x,y=motion?e.motion.y:e.button.y;
        if(!motion&&e.type==SDL_MOUSEBUTTONDOWN){
            if(ph.panel||ph.opened||on_hub(x,y)||y>=ph.bottom){touch_start(x,y);return;}
            if(can_drive()&&SDL_PointInRect((&(SDL_Point){x,y}),&app.frame)){
                ph.mouse=e.button.button==SDL_BUTTON_RIGHT?2:1;
                move_cursor(x,y,1);mouse(1,ph.mouse-1);
            }
        } else if(!motion) {
            if(ph.mouse){move_cursor(x,y,1);mouse(2,ph.mouse-1);ph.mouse=0;}
            else touch_end(x,y);
        } else if(ph.gesture==WHEEL||ph.gesture==MOVE_WHEEL)touch_move(x,y);
        else if(!ph.panel&&!ph.opened&&(ph.mouse||SDL_PointInRect((&(SDL_Point){x,y}),&app.frame)))move_cursor(x,y,1);
        return;
    }
    if(e.type==SDL_TEXTINPUT&&ph.keyboard>=SOFT_KEYS) {
        if(ph.keyboard==SOFT_KEYS)type_text(e.text.text);
        else if(strlen(ph.line)+strlen(e.text.text)<sizeof(ph.line))strcat(ph.line,e.text.text);
    }
    if(e.type!=SDL_KEYDOWN&&e.type!=SDL_KEYUP)return;
    int down=e.type==SDL_KEYDOWN;
    SDL_Keycode k=e.key.keysym.sym;
    if(k==SDLK_AC_BACK||(k==SDLK_ESCAPE&&(ph.panel||ph.keyboard||ph.opened))){
        if(down&&!e.key.repeat)phone_back();
        return;
    }
    if(ph.keyboard==CHAT_KEYS||ph.keyboard==LINE_KEYS) {
        if(down&&k==SDLK_RETURN)send_line();
        if(down&&k==SDLK_BACKSPACE&&ph.line[0]){
            int n=(int)strlen(ph.line);
            do{--n;}while(n&&(ph.line[n]&192)==128);ph.line[n]=0;
        }
    } else if(!ph.panel&&!ph.opened&&can_drive()){
        /* Android's IME can emit synthetic character keydowns as well as committed text. */
        if(ph.keyboard==SOFT_KEYS&&k!=SDLK_BACKSPACE&&k!=SDLK_RETURN&&k!=SDLK_TAB&&
           k!=SDLK_LEFT&&k!=SDLK_RIGHT&&k!=SDLK_UP&&k!=SDLK_DOWN)return;
        int code=vk(k);
        if(k>=SDLK_F1&&k<=SDLK_F12)code=112+(k-SDLK_F1);
        if(code)key_event(code,down);
    }
}
