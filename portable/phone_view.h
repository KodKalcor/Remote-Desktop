/* Two concentric, mirrored arcs. Drawing and hit testing share radii and angles. */
static void shade(SDL_Rect r,int bg,int alpha) {
    SDL_SetRenderDrawBlendMode(app.render,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(app.render,bg>>16,bg>>8,bg,alpha);
    SDL_RenderFillRect(app.render,&r);
}
/* Every interior sample belongs to the wheel, even where an inner and
 * outer sector meet. Only the outside silhouette is allowed to be translucent.
 * Render in physical pixels and reuse the texture until its palette changes. */
typedef struct { int radius,count,paint[17]; } WheelStyle;
static WheelStyle last_wheel;
static SDL_Texture *disc;
static unsigned mix_rgb(unsigned a,unsigned b,float weight) {
    unsigned t=(unsigned)(SDL_clamp(weight,0.f,1.f)*256+.5f),u=256-t;
    return (((a&0xff00ff)*u+(b&0xff00ff)*t)>>8&0xff00ff)|
           (((a&0x00ff00)*u+(b&0x00ff00)*t)>>8&0x00ff00);
}
static unsigned wedge_rgb(const int *colors,int count,float turn,float radius) {
    float q=turn*count;
    int i=SDL_clamp((int)q,0,count-1);
    float t=q-i;
    int other=t<.5f?i-1:i+1;
    unsigned rgb=colors[i];
    if(other<0||other>=count)return rgb;
    float d=SDL_min(t,1-t)*radius*(3.14159265f/count);
    if(d<1.6f){
        rgb=mix_rgb(rgb,colors[other],.5f-d*.55f);
        rgb=mix_rgb(rgb,0x84ccef,.34f*(1.f-d/1.6f));
    }
    return rgb;
}
static unsigned wheel_pixel(const WheelStyle *style,float x,float y) {
    float r=sqrtf(x*x+y*y),hub=.255f*style->radius,ring=.636f*style->radius;
    const unsigned center=0x10233a;
    if(r<hub-1)return 0xff000000|center;
    float radius=style->count?style->radius:ring;
    if(r>radius+1||x < -1)return center|((unsigned)(SDL_clamp(hub+.5f-r,0.f,1.f)*255)<<24);
    float turn=.5f+atan2f(y,SDL_max(x,0.f))/3.14159265f;
    unsigned rgb=wedge_rgb(style->paint,7,turn,r);
    if(style->count&&r>ring-2) {
        unsigned outer=wedge_rgb(style->paint+7,style->count,turn,r);
        rgb=mix_rgb(rgb,outer,.5f+(r-ring)*.75f);
        rgb=mix_rgb(rgb,0x98dcf7,.36f*(1.f-fabsf(r-ring)/1.6f));
    }
    rgb=mix_rgb(center,rgb,.5f+(r-hub)*.75f);
    float cover=SDL_max(hub-r,SDL_min(radius-r,x));
    unsigned alpha=(unsigned)(255*SDL_clamp(.5f+cover,0.f,1.f)+.5f);
    return rgb|(alpha<<24);
}
static void draw_disc(void) {
    float scale=1.f;SDL_RenderGetScale(app.render,&scale,NULL);
    WheelStyle style={.radius=SDL_clamp((int)ceilf(ph.outer*scale),100,1400),.count=sectors()};
    for(int k=0;k<7+style.count;k++) {
        int row=k>=7,i=row?k-7:k,id=row?10+i:1+i;
        int active=row&&((ph.branch==INPUTS&&((i==3&&ph.mode)||(i==4&&!ph.mode)))||
             (ph.branch==SCREENS&&i&&which_screen(i)==app.displays.active)||
             (ph.branch==ACTIONS&&((i==9&&clip.movie)||(i==8&&ph.sound))));
        style.paint[k]=!enabled_sector(id)?0x687889:ph.hover==id||ph.branch==id?0xf09a19:
             id==HANGUP?0xe85a39:active?0x239b78:row?0x208abb:0x187ab1;
    }
    int c=style.radius+2,w=c+(int)(style.radius*.255f)+3,h=c*2;
    if(!disc||memcmp(&style,&last_wheel,sizeof(style))){
        if(disc&&style.radius!=last_wheel.radius){SDL_DestroyTexture(disc);disc=NULL;}
        if(!disc)disc=SDL_CreateTexture(app.render,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,w,h);
        void *pixels;int pitch;
        if(!disc||SDL_LockTexture(disc,NULL,&pixels,&pitch))return;
        for(int j=0;j<h;j++) {
            Uint32 *row=(Uint32*)((char*)pixels+j*pitch);
            for(int i=0;i<w;i++)row[i]=wheel_pixel(&style,c-i-.5f,j-c+.5f);
        }
        SDL_UnlockTexture(disc);SDL_SetTextureBlendMode(disc,SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(disc,SDL_ScaleModeLinear);
        last_wheel=style;
    }
    float k=ph.outer/style.radius;
    SDL_FRect dst={ph.cx-(ph.left?w-c:c)*k,ph.cy-c*k,w*k,h*k};
    SDL_RenderCopyExF(app.render,disc,NULL,&dst,0,NULL,ph.left?SDL_FLIP_HORIZONTAL:SDL_FLIP_NONE);
}
static void glyph_line(float x,float y,float a,float b) {
    float dx=a-x,dy=b-y,len=sqrtf(dx*dx+dy*dy);
    if(len<.01f)return;
    dx/=len;dy/=len;
    float scale;SDL_RenderGetScale(app.render,&scale,NULL);
    float aa=.6f/SDL_max(1.f,scale),half=.85f;
    SDL_Color ink;SDL_GetRenderDrawColor(app.render,&ink.r,&ink.g,&ink.b,&ink.a);
    SDL_Vertex v[8];int ix[18];
    for(int i=0;i<4;i++){
        float p=(i<2?-1:1)*(half+(i==0||i==3?aa:-aa));
        SDL_Color color=ink;if(i==0||i==3)color.a=0;
        v[2*i]=(SDL_Vertex){{x-dy*p-dx*.45f,y+dx*p-dy*.45f},color,{0,0}};
        v[2*i+1]=(SDL_Vertex){{a-dy*p+dx*.45f,b+dx*p+dy*.45f},color,{0,0}};
        if(i<3){int j=i*2,t[]={j,j+1,j+2,j+2,j+1,j+3};memcpy(ix+i*6,t,sizeof(t));}
    }
    SDL_RenderGeometry(app.render,NULL,v,8,ix,18);
}
static void rim(int x,int y,int radius) {
    for(int i=0;i<32;i++) {
        float a=i*.19634954f,b=a+.19634954f;
        glyph_line(x+radius*cosf(a),y+radius*sinf(a),x+radius*cosf(b),y+radius*sinf(b));
    }
}
static void icon(int x,int y,int code,int fg) {
    color(fg);
    #define STROKE(a,b,c,d) glyph_line(x+(a),y+(b),x+(c),y+(d))
    #define OUTLINE(a,b,c,d) do {STROKE(a,b,a+c-1,b);STROKE(a,b,a,b+d-1);STROKE(a+c-1,b,a+c-1,b+d-1);STROKE(a,b+d-1,a+c-1,b+d-1);}while(0)
    switch(code){
    case TOOLS:
        STROKE(-10,9,3,-4);STROKE(-7,11,5,-2);
        STROKE(2,-4,1,-9);STROKE(1,-9,5,-12);STROKE(5,-12,5,-6);
        STROKE(5,-6,11,-6);STROKE(11,-6,8,-2);STROKE(8,-2,5,-2);break;
    case INPUTS:case 12:
        OUTLINE(-13,-8,27,17);
        for(int i=-9;i<11;i+=4){STROKE(i,-4,i+1,-4);STROKE(i,0,i+1,0);}
        STROKE(-6,4,6,4);break;
    case SCREENS:case 26:
        OUTLINE(-12,-9,25,17);STROKE(0,7,0,10);STROKE(-6,10,6,10);break;
    case DOCUMENTS:
        STROKE(-9,-12,3,-12);STROKE(3,-12,9,-6);STROKE(9,-6,9,12);STROKE(9,12,-9,12);STROKE(-9,12,-9,-12);
        STROKE(-5,1,4,1);STROKE(0,-3,4,1);STROKE(0,5,4,1);break;
    case MESSAGES:
        OUTLINE(-11,-10,23,18);STROKE(1,7,7,12);STROKE(7,12,7,7);STROKE(-6,-4,6,-4);STROKE(-6,0,2,0);break;
    case ACTIONS:
        STROKE(4,-12,-6,1);STROKE(-6,1,0,1);STROKE(0,1,-4,12);STROKE(-4,12,7,-2);STROKE(7,-2,1,-2);STROKE(1,-2,4,-12);break;
    case HANGUP:STROKE(-9,-9,9,9);STROKE(9,-9,-9,9);break;
    case 11:STROKE(-10,-9,12,0);STROKE(12,0,-10,9);STROKE(-10,9,-6,0);STROKE(-6,0,-10,-9);STROKE(-6,0,10,0);break;
    case 13:
        rounded((SDL_Rect){x-8,y-12,16,24},8,fg);color(0x186095);
        STROKE(0,-11,0,-3);STROKE(-8,-3,7,-3);break;
    case 14:OUTLINE(-12,-9,25,19);STROKE(-11,3,11,3);STROKE(0,3,0,8);break;
    case 20:OUTLINE(-12,-7,25,17);STROKE(-5,-10,5,-10);rim(x,y+1,5);break;
    case 21:case 22:{
        int d=code==21?-1:1;
        STROKE(0,-d*8,0,d*10);STROKE(-7,d*3,0,d*10);STROKE(7,d*3,0,d*10);STROKE(-8,-d*10,8,-d*10);break;
    }
    case 24:STROKE(-9,-8,0,-12);STROKE(0,-12,9,-8);STROKE(9,-8,8,3);STROKE(8,3,0,12);STROKE(0,12,-8,3);STROKE(-8,3,-9,-8);break;
    case 27:rim(x,y,8);STROKE(-12,0,12,0);STROKE(0,-12,0,12);break;
    case 28:OUTLINE(-11,-4,7,9);STROKE(-5,-4,2,-10);STROKE(2,-10,2,10);STROKE(2,10,-5,4);STROKE(7,-5,10,0);STROKE(10,0,7,5);break;
    case 29:rim(x,y,11);rounded((SDL_Rect){x-6,y-6,12,12},6,fg);break;
    default: {
        const char *s=code==10?"F1":code==23?"i":code==25?"Ctrl":"?";
        label((SDL_Rect){x-18,y-16,36,32},s,fg,code==25?19:27,0);
    }}
    #undef STROKE
    #undef OUTLINE
}
static void wheel_draw(void) {
    int x=(int)ph.cx,y=(int)ph.cy;
    int r=ph.opened?(int)ph.hub:29;
    int faint=!ph.opened&&SDL_GetTicks()-ph.last_menu>3200;
    SDL_SetRenderDrawBlendMode(app.render,SDL_BLENDMODE_BLEND);
    if(ph.opened){
        draw_disc();
        for(int row=0;row<2;row++){
            int n=row?sectors():7;
            for(int i=0;i<n;i++) {
                int id=row?10+i:1+i;
                float t=3.14159265f/n,start=t*i-1.57079633f;
                float a=row?ph.inner:ph.hub,b=row?ph.outer:ph.inner;
                int ix=x+(int)((ph.left?1:-1)*cosf(start+t*.5f)*(a+b)/2);
                int iy=y+(int)(sinf(start+t*.5f)*(a+b)/2);
                if(row&&ph.branch==SCREENS&&i) {
                    char number[12];int s=which_screen(i);
                    if(s<0)strcpy(number,"...");else snprintf(number,sizeof(number),"%d",s);
                    label((SDL_Rect){ix-20,iy-21,40,42},number,PAPER,31,0);
                } else icon(ix,iy,row?(ph.branch==ACTIONS?20+i:ph.branch==SCREENS?26:id):id,PAPER);
            }
        }
    }
    if(!ph.opened)rounded((SDL_Rect){x-r,y-r,2*r,2*r},r,faint?0x2d3b49:0x152636);
    SDL_SetTextureAlphaMod(logo,faint?135:255);
    SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){x-19,y-19,38,38});
    SDL_SetTextureAlphaMod(logo,255);
    if(ph.unread||transfer.state==OFFERED||*ph.clipboard)
        rounded((SDL_Rect){x+(ph.left?13:-25),y-23,13,13},6,0xff6757);
    if(ph.hover&&ph.opened){
        const char *s=sector_name(ph.hover);
        rounded((SDL_Rect){ph.width/2-148,ph.bottom-51,296,42},20,PAPER);
        label((SDL_Rect){ph.width/2-140,ph.bottom-51,280,42},s,INK,18,0);
    }
}
static void keybar(void) {
    int y=ph.bottom,w=ph.width;
    if(!ph.keyboard)return;
    if(ph.keyboard==LINE_KEYS||ph.keyboard==CHAT_KEYS) {
        box((SDL_Rect){0,y,w,46},BG);
        rounded((SDL_Rect){10,y+2,w-72,40},10,PAPER);
        const char *s=ph.line;
        if(strlen(s)>58){s+=strlen(s)-58;while((*s&192)==128)s++;}
        label((SDL_Rect){22,y+3,w-91,38},*s?s:ph.keyboard==CHAT_KEYS?"Сообщение":"Ввести текст на ПК",*s?INK:MUTED,19,1);
        rounded((SDL_Rect){w-54,y+2,42,40},16,BLUE);icon(w-33,y+21,11,PAPER);
        if(hit((SDL_Rect){w-59,y,59,46}))send_line();
        y+=46;
    }
    if(ph.keyboard!=CHAT_KEYS) {
        if(button(w-111,y+4,50,ph.keyboard==FUNCTION_KEYS?"АБВ":"F1",PAPER)) {
            keypad(ph.keyboard==FUNCTION_KEYS?SOFT_KEYS:FUNCTION_KEYS);return;
        }
        if(button(w-55,y+4,48,"X",PAPER)){keypad(CLOSE_KEYS);return;}
        if(ph.keyboard==FUNCTION_KEYS) {
            y+=52;box((SDL_Rect){0,y,w,198},0x253343);
            for(int i=0;i<36;i++) {
                int mod=-1;
                for(int j=0;j<4;j++)if(mod_keys[j]==fn_keys[i])mod=j;
                int x=(i%9)*w/9+2,sw=(i%9+1)*w/9-x-2;
                if(button(x,y+4+(i/9)*48,sw,key_labels[i],mod>=0&&(ph.mods&(1<<mod))?BLUE:PAPER)) {
                    if(mod>=0)ph.mods^=1<<mod;
                    else tap_key(fn_keys[i]);
                }
            }
        }
    }
}
static void chat_draw(void) {
    int y=ph.bottom-8+ph.chat_offset;
    SDL_Rect clipbox={0,65,ph.width,SDL_max(1,ph.bottom-65)};
    SDL_RenderSetClipRect(app.render,&clipbox);
    int chars=SDL_max(22,(ph.width-110)/10);
    for(int i=ph.chat_n-1;i>=0;i--) {
        char *s=ph.chat[i];
        int offsets[220]={0},lines=1,col=0;
        for(int j=0;s[j]&&lines<219;j++){
            if((s[j]&192)==128)continue;
            if(++col>chars||s[j]=='\n'){
                offsets[lines++]=j+(s[j]=='\n');col=s[j]=='\n'?0:1;
            }
        }
        offsets[lines]=(int)strlen(s);
        int height=lines*23+16;
        y-=height;
        int x=ph.mine[i]?76:14;
        if(y+height>64&&y<ph.bottom) {
            rounded((SDL_Rect){x,y,ph.width-90,height},12,ph.mine[i]?BLUE:PAPER);
            for(int j=0;j<lines;j++){
                if(y+23*j>ph.bottom||y+23*j<20)continue;
                char next=s[offsets[j+1]];s[offsets[j+1]]=0;
                label((SDL_Rect){x+12,y+7+23*j,ph.width-114,23},s+offsets[j],ph.mine[i]?PAPER:INK,19,1);
                s[offsets[j+1]]=next;
            }
        }
        y-=10;
    }
    if(!ph.chat_n)label(clipbox,"Сообщения видны только участникам сеанса",MUTED,18,0);
    SDL_RenderSetClipRect(app.render,NULL);
    ph.scroll=SDL_max(0,70+ph.chat_offset-y);
    keybar();
}
static int option(int x,int y,const char *name,int on) {
    if(on<0)return button(x,y,364,name,PAPER);
    SDL_Rect r={x,y,364,42};
    rounded(r,9,PAPER);
    label((SDL_Rect){x+13,y,295,42},name,INK,19,1);
    rounded((SDL_Rect){x+308,y+9,43,24},12,on?BLUE:LINE);
    rounded((SDL_Rect){x+(on?329:310),y+11,20,20},10,PAPER);
    return hit(r);
}
static void sheet(void) {
    const char *titles[]={"","Настройки сеанса","Ввод","Отображение","Аудио","Права доступа","Чат","Файлы и текст","Сведения о сеансе","Закрыть сеанс","","Полученный текст","Полученный файл"};
    int w=ph.width,x=(w-364)/2,y=76;
    box((SDL_Rect){0,0,w,ph.height},BG);
    box((SDL_Rect){0,0,w,62},PAPER);
    color(BLUE);glyph_line(18,31,40,31);glyph_line(18,31,29,20);glyph_line(18,31,29,42);
    label((SDL_Rect){55,0,w-65,62},titles[ph.panel],INK,25,1);
    if(hit((SDL_Rect){0,0,55,62})){phone_back();return;}
    if(ph.panel==CHAT){chat_draw();return;}
    if(ph.panel==SETTINGS){
        const int to[]={POINTER,DISPLAY,SOUND,RIGHTS,DETAILS};
        for(int i=0;i<5;i++)if(option(x,y+50*i,titles[to[i]],-1)){panel(to[i]);return;}
        if(option(x,y+250,"Как управлять",-1)){ph.step=0;panel(WALK);}
    } else if(ph.panel==POINTER) {
        if(option(x,y,"Управление мышью и клавиатурой",!ph.paused&&(app.access&2))) {
            if(app.access&2){all_up();ph.paused=!ph.paused;}else tip("Владелец разрешил только просмотр");
        }
        if(option(x,y+50,"Показывать клавиатуру при входе",ph.auto_keyboard)){ph.auto_keyboard^=1;save_input();}
        label((SDL_Rect){x,y+99,364,39},"Режим управления",MUTED,18,1);
        if(option(x,y+140,"Прямая мышь",ph.mode)){ph.mode=1;save_input();}
        if(option(x,y+190,"Сенсорная панель",!ph.mode)){ph.mode=0;save_input();}
        if(option(x,y+240,"Кнопка меню слева",ph.left)){ph.left^=1;save_input();}
    } else if(ph.panel==DISPLAY) {
        const char *q[]={"Максимальная скорость","Баланс качества и отклика","Максимальное качество"};
        for(int i=0;i<3;i++)if(option(x,y+47*i,q[i],ph.quality==i))save_quality(i);
        if(option(x,y+141,"Учитывать задержку сети",ph.adaptive)){ph.adaptive^=1;push_quality(ph.quality);}
        if(option(x,y+188,"Сохранять мелкие детали",ph.sharp)){ph.sharp^=1;push_quality(ph.quality);}
        if(option(x,y+235,"Показывать указатель",ph.visible))ph.visible^=1;
        if(option(x,y+282,"Следовать за указателем",ph.follow))ph.follow^=1;
    } else if(ph.panel==SOUND){
        if(option(x,y,"Звук с удалённого ПК",ph.sound))listen_pc(!ph.sound);
        label((SDL_Rect){x,y+56,364,40},app.access&16?"Доступ к звуку разрешён":"Разрешение включает владелец ПК",MUTED,19,0);
    } else if(ph.panel==RIGHTS) {
        const char *items[]={"Просмотр","Управление","Файлы и текст","Звук ПК"};
        const int bits[]={1,2,8,16};
        for(int i=0;i<4;i++){
            int yes=!!(app.access&bits[i]);
            label((SDL_Rect){x,y+45*i,205,42},items[i],INK,20,1);
            label((SDL_Rect){x+205,y+45*i,159,42},yes?"Разрешено":"Выключено",yes?GREEN:MUTED,19,0);
        }
        label((SDL_Rect){x,y+200,364,47},"Разрешения меняет владелец компьютера",MUTED,19,0);
    } else if(ph.panel==DETAILS){
        char id[16],str[140];format_id(id,app.target);
        label((SDL_Rect){x,y,364,48},id,BLUE,30,0);
        snprintf(str,sizeof(str),"Экран %d / %d    %d x %d",SDL_max(app.displays.active,1),SDL_max(app.displays.count,1),app.w,app.h);
        label((SDL_Rect){x,y+57,364,45},str,INK,22,0);
        snprintf(str,sizeof(str),"Задержка %d мс     %d кадр/с",ph.latency,ph.framerate);
        label((SDL_Rect){x,y+104,364,45},str,INK,21,0);
        label((SDL_Rect){x,y+155,364,45},app.phone_protocol?"Windows   /   TLS":"Защищённое соединение TLS",GREEN,19,0);
        if(button(x,y+223,364,"Вернуться к рабочему столу",BLUE))panel(BASE);
    } else if(ph.panel==FILES) {
        if(!(app.access&8)){label((SDL_Rect){x,y,364,50},"Нужно разрешение «Файлы и текст»",MUTED,20,0);return;}
        if(transfer.state==OFFERED&&button(x,y,364,"Принять файл",BLUE))panel(ACCEPT);
        else if(!transfer.state&&button(x,y,364,"Отправить файл на ПК",BLUE))media_pick();
        else if(transfer.state&&transfer.state!=OFFERED){
            char s[120];snprintf(s,sizeof(s),"Передача файла   %.0f %%",100.*transfer.pos/SDL_max(1u,transfer.size));
            label((SDL_Rect){x,y,364,40},s,INK,20,0);
        }
        if(button(x,y+55,364,"Отправить текст из буфера",PAPER)) {
            char *s=SDL_GetClipboardText();
            if(s&&*s&&strlen(s)<=65536&&!rd_send(&app,RD_MSG_CLIPBOARD,s,(unsigned)strlen(s)))tip("Ожидание согласия на ПК");
            else tip("Нет текста или он длиннее 64 КБ");
            SDL_free(s);
        }
        if(*ph.clipboard&&button(x,y+110,364,"Посмотреть полученный текст",TINT))panel(PASTE);
        label((SDL_Rect){x,y+176,364,40},"Для приёма предложите файл на компьютере",MUTED,18,0);
        label((SDL_Rect){x,y+211,364,40},"Один файл за раз, до 256 МБ",MUTED,18,0);
    } else if(ph.panel==PASTE) {
        char s[82]={0};size_t len=SDL_min(strlen(ph.clipboard),78u);
        while(len&&(ph.clipboard[len]&192)==128)len--;
        memcpy(s,ph.clipboard,len);if(ph.clipboard[len])strcat(s,"...");
        label((SDL_Rect){x,y,364,65},s,INK,19,0);
        int yes=button(x,y+85,364,"Скопировать в буфер телефона",BLUE);
        if(yes||button(x,y+145,364,"Отклонить",PAPER)){
            if(yes)tip(SDL_SetClipboardText(ph.clipboard)?"Не удалось скопировать":"Текст скопирован");
            memset(ph.clipboard,0,sizeof(ph.clipboard));panel(FILES);
        }
    } else if(ph.panel==ACCEPT) {
        if(transfer.state!=OFFERED){panel(FILES);return;}
        char size[64];snprintf(size,64,"%.2f МБ",transfer.size/1048576.);
        label((SDL_Rect){x,y,364,50},transfer.name,INK,21,0);
        label((SDL_Rect){x,y+51,364,38},size,MUTED,20,0);
        if(button(x,y+102,364,"Принять и сохранить",BLUE))media_accept(1);
        if(button(x,y+154,364,"Отклонить",PAPER))media_accept(0);
    } else if(ph.panel==LEAVE){
        label((SDL_Rect){x,y,364,65},"Завершить подключение к компьютеру?",INK,23,0);
        if(button(x,y+96,364,"Завершить сеанс",RED)){
            rd_send(&app,RD_MSG_DISCONNECT,NULL,0);stop("Сеанс завершён");return;
        }
        if(button(x,y+148,364,"Продолжить",PAPER))panel(BASE);
    }
}
static void learn(void) {
    const char *title[]={"Меню сеанса","Ввод и клавиатура","Выбор монитора","Жесты"};
    const char *line1[]={"Коснитесь кнопки или удерживайте её.","Выберите мышь или сенсорную панель.","Нажмите на экран и выберите номер.","Сводите и разводите пальцы для масштаба."};
    const char *line2[]={"Для переноса нажмите дважды и тяните.","Удержание заменяет правый щелчок.","Зелёный сектор показывает текущий экран.","Двумя пальцами прокручивайте страницу."};
    int x=(ph.width-360)/2,y=ph.height-203;
    shade((SDL_Rect){0,0,ph.width,ph.height},0x071734,110);
    ph.opened=ph.step==1||ph.step==2;
    ph.branch=ph.step==1?INPUTS:ph.step==2?SCREENS:0;
    wheel_draw();
    rounded((SDL_Rect){x,y,360,182},18,PAPER);
    label((SDL_Rect){x+17,y+9,318,34},title[ph.step],BLUE,23,1);
    label((SDL_Rect){x+17,y+46,326,31},line1[ph.step],INK,18,1);
    label((SDL_Rect){x+17,y+76,326,31},line2[ph.step],INK,18,1);
    if(button(x+15,y+121,151,"Пропустить",TINT)||(button(x+184,y+121,160,ph.step==3?"Понятно":"Далее",BLUE)&&++ph.step==4)){
        ph.step=0;save_input();panel(BASE);
        if(ph.auto_keyboard&&can_drive())keypad(SOFT_KEYS);
    }
}
static void phone_draw(int w,int h) {
    phone_size(w,h);
    Uint32 now=SDL_GetTicks();
    if(now-ph.last_stats>=1000){ph.framerate=ph.frame_count*1000/(now-ph.last_stats);ph.frame_count=0;ph.last_stats=now;}
    if(ph.pending&&now-ph.requested>6000){ph.pending=0;tip("Экран пока недоступен");}
    if(ph.opened&&!ph.gesture&&now-ph.last_menu>9000)ph.opened=ph.branch=0;
    click=ph.overlay;ph.overlay=0;
    box((SDL_Rect){0,0,w,h},0x040609);
    if(app.image){
        SDL_RenderSetClipRect(app.render,&(SDL_Rect){0,0,w,ph.bottom});
        SDL_RenderCopy(app.render,app.image,NULL,&app.frame);
        if(ph.visible&&ph.cursor&&!ph.pending){
            float x=app.frame.x+ph.pointer_x*app.frame.w,y=app.frame.y+ph.pointer_y*app.frame.h;
            for(int i=0;i<2;i++){
                SDL_Color c=i?(SDL_Color){251,253,255,255}:(SDL_Color){4,18,39,255};
                SDL_Vertex v[]={{{x+2*i,y+4*i},c,{0,0}},{{x+2*i,y+23-4*i},c,{0,0}},
                    {{x+7+i,y+16-i},c,{0,0}},{{x+18-5*i,y+14-i},c,{0,0}}};
                int ix[]={0,1,2,0,2,3};SDL_RenderGeometry(app.render,NULL,v,4,ix,6);
            }
        }
        SDL_RenderSetClipRect(app.render,NULL);
    }else label((SDL_Rect){0,h/3,w,40},"Ожидание изображения",PAPER,22,0);
    if(clip.movie){
        rounded((SDL_Rect){12,11,101,32},14,RED);
        label((SDL_Rect){12,11,101,32},"Запись",PAPER,19,0);
    }
    if(ph.panel==WALK)learn();
    else if(ph.panel)sheet();
    else {keybar();wheel_draw();}
    if((Sint32)(ph.notice_until-now)>0&&!ph.hover){
        int y=SDL_max(8,ph.bottom-63);
        rounded((SDL_Rect){w/2-182,y,364,44},20,TINT);
        label((SDL_Rect){w/2-172,y,344,44},ph.notice,INK,19,0);
    }
    click=0;
}
