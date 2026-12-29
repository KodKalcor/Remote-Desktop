/* Linux and macOS use the same preferences as the compact client. Render the
 * long forms in their own viewport so clicks stay relative to the fields. */
static const struct {int page;const char *name;} desktop_pages[]={
    {2,"Интерфейс"}, {6,"Безопасность"}, {13,"Приватность"}, {14,"Отображение"},
    {12,"Сеть и события"}, {9,"Профиль WebDAV"}, {8,"Обновления"}, {7,"О программе"}
};
static int desktop_index(void){
    for(int i=0;i<(int)SDL_arraysize(desktop_pages);i++)if(pane==desktop_pages[i].page)return i;
    return -1;
}
static void desktop_switch(int index){
    if(index>=0&&desktop_pages[index].page==pane)return;
    if(pane==8&&update_pending())update_decide(0);
    if(index>=0&&desktop_pages[index].page==12)events_page=0;
    navigate(index<0?0:desktop_pages[index].page);
}
static void desktop_key(SDL_Keycode k){
    int i=desktop_index(),n=(int)SDL_arraysize(desktop_pages);
    if(i<0||app.focus)return;
    if(k==SDLK_UP||k==SDLK_DOWN)desktop_switch((i+(k==SDLK_UP?n-1:1))%n);
}
static void desk_icon(int page,int x,int y,int c){
    color(c);
    switch(page){
    case 2:
        for(int i=0;i<3;i++){
            int dy=y-6+i*6,dx=x+(i==1?3:-3);
            glyph_line(x-8,dy,x+8,dy);rounded((SDL_Rect){dx-2,dy-2,5,5},2,c);
        }break;
    case 6:
        rounded((SDL_Rect){x-7,y-1,15,10},2,c);
        glyph_line(x-4,y,x-4,y-6);glyph_line(x+4,y,x+4,y-6);
        glyph_line(x-4,y-6,x-2,y-8);glyph_line(x+4,y-6,x+2,y-8);glyph_line(x-2,y-8,x+2,y-8);
        box((SDL_Rect){x,y+2,1,4},PAPER);break;
    case 13:
        for(int i=-1;i<=1;i+=2){
            glyph_line(x-9,y,x-4,y+i*5);glyph_line(x-4,y+i*5,x+4,y+i*5);glyph_line(x+4,y+i*5,x+9,y);
        }
        rounded((SDL_Rect){x-2,y-2,5,5},2,c);break;
    case 14:
        for(int i=-1;i<=1;i+=2){
            glyph_line(x-8,y-1+6*i,x+8,y-1+6*i);glyph_line(x+8*i,y-7,x+8*i,y+5);
        }
        glyph_line(x,y+5,x,y+8);glyph_line(x-4,y+8,x+4,y+8);break;
    case 12:
        for(int i=0;i<4;i++)rounded((SDL_Rect){x-9+5*i,y+3-4*i,3,5+4*i},1,c);
        break;
    case 9:
        rounded((SDL_Rect){x-4,y-8,9,9},4,c);rounded((SDL_Rect){x-8,y+3,17,6},3,c);break;
    case 8:
        for(int i=-1;i<=1;i+=2){
            glyph_line(x-i*7,y-i*2,x-i*3,y-i*6);glyph_line(x-i*3,y-i*6,x+i*7,y-i*6);
            glyph_line(x+i*7,y-i*6,x+i*4,y-i*9);glyph_line(x+i*7,y-i*6,x+i*4,y-i*3);
        }break;
    default:
        rounded((SDL_Rect){x-8,y-8,17,17},8,c);
        label((SDL_Rect){x-7,y-8,15,17},"i",PAPER,17,0);break;
    }
}
static void desk_card(int x,int y,int w,int h,const char *name){
    rounded((SDL_Rect){x,y,w,h},11,LINE);
    rounded((SDL_Rect){x+1,y+1,w-2,h-2},10,PAPER);
    label((SDL_Rect){x+20,y+10,w-40,34},name,INK,22,1);
}
static void desk_toggle(int x,int y,int w,const char *name,int *state){
    label((SDL_Rect){x+20,y,w-100,43},name,INK,19,1);
    rounded((SDL_Rect){x+w-62,y+10,42,23},12,*state?BLUE:LINE);
    rounded((SDL_Rect){x+w-59+(*state?19:0),y+13,17,17},9,0xffffff);
    if(hit((SDL_Rect){x+7,y,w-14,43})){
        *state=!*state;
        if(state==&night)appearance(1);
        else{if(state==&book.layout)page=0;library(1);}
    }
}
static void desk_link(const char *url){
    if(SDL_OpenURL(url))strcpy(app.status,"Не удалось открыть ссылку в браузере");
}
static void desktop_settings(int width,int height,int index){
    enum {SIDEBAR=210};
    int w=SDL_min(width-SIDEBAR-44,680),x=SIDEBAR+(width-SIDEBAR-w)/2;
    box((SDL_Rect){0,0,width,45},PAPER);box((SDL_Rect){0,45,width,1},LINE);
    SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){14,9,27,27});
    label((SDL_Rect){51,0,155,45},"Remote Desktop",INK,21,1);
    label((SDL_Rect){214,0,184,45},"Новое подключение",MUTED,18,0);
    label((SDL_Rect){403,0,148,45},"Настройки",BLUE,19,0);
    box((SDL_Rect){403,42,148,3},BLUE);
    if(hit((SDL_Rect){0,0,400,45})){desktop_switch(-1);return;}
    box((SDL_Rect){0,46,SIDEBAR,height-46},PAPER);
    box((SDL_Rect){SIDEBAR,46,1,height-46},LINE);
    label((SDL_Rect){21,57,175,40},"Настройки",INK,24,1);
    for(int i=0;i<(int)SDL_arraysize(desktop_pages);i++){
        SDL_Rect r={9,105+i*46+(i>=6?14:0),SIDEBAR-18,42};
        if(i==index){
            rounded(r,8,TINT);
            box((SDL_Rect){r.x,r.y+8,3,26},BLUE);
        }
        desk_icon(desktop_pages[i].page,31,r.y+21,i==index?BLUE:MUTED);
        label((SDL_Rect){53,r.y,144,r.h},desktop_pages[i].name,i==index?BLUE:INK,18,1);
        if(hit(r)){desktop_switch(i);return;}
    }
    label((SDL_Rect){18,height-50,184,32},"Версия " RD_VERSION,MUTED,16,1);
    label((SDL_Rect){x,56,w,42},desktop_pages[index].name,INK,27,1);
    if(pane==2){
        desk_card(x,110,w,102,"Оформление");
        desk_toggle(x,154,w,"Тёмная тема",&night);
        desk_card(x,228,w,198,"Адресная книга");
        desk_toggle(x,273,w,"Показывать устройства списком",&book.layout);
        desk_toggle(x,318,w,"Показывать значки устройств",&book.preview);
        if(button(x+20,367,227,"Профиль WebDAV",TINT))navigate(9);
    }else if(pane==13){
        desk_card(x,110,w,208,"История на этом устройстве");
        desk_toggle(x,155,w,"Сохранять историю и события",&book.history);
        label((SDL_Rect){x+20,204,w-40,32},"Журнал сети можно очистить отдельно от истории сеансов.",MUTED,17,1);
        if(button(x+20,253,w-40,ask?"Подтвердить очистку":"Очистить историю сеансов",ask?RED:TINT)){
            if(ask){clear_visits();ask=0;}else ask=1;
        }
        desk_card(x,334,w,113,"Действия в сеансах");
        if(button(x+20,385,230,"Сеть и события",TINT)){events_page=0;navigate(12);}
    }else if(pane==14){
        const char *names[]={"Скорость","Баланс","Качество"};
        const char *tips[]={"Быстрый отклик при медленной связи.","Плавная работа при обычном соединении.","Больше деталей для текста и изображений."};
        int bw=(w-60)/3;
        desk_card(x,110,w,160,"Качество изображения");
        for(int i=0;i<3;i++)
            if(button(x+20+i*(bw+10),166,bw,names[i],book.quality==i?BLUE:TINT)){book.quality=i;library(1);}
        label((SDL_Rect){x+20,218,w-40,32},tips[SDL_clamp(book.quality,0,2)],MUTED,18,1);
        desk_card(x,286,w,135,"Сохранённые устройства");
        desk_toggle(x,330,w,"Хранить качество для каждого устройства",&book.per_device);
        label((SDL_Rect){x+20,373,w-40,30},"Свой режим можно выбрать в карточке компьютера.",MUTED,17,1);
    }else if(pane==8){
        const char *names[]={"Спрашивать перед загрузкой и установкой","Устанавливать автоматически","Только по запросу"};
        const int order[]={1,0,2};
        desk_card(x,110,w,216,"Проверка обновлений");
        for(int i=0;i<3;i++){
            int y=164+i*48;
            int active=update_mode()==order[i];
            SDL_Rect r={x+16,y,w-32,42};
            if(active)rounded(r,7,TINT);
            rounded((SDL_Rect){x+27,y+12,18,18},9,active?BLUE:MUTED);
            rounded((SDL_Rect){x+29,y+14,14,14},7,active?TINT:PAPER);
            if(active)rounded((SDL_Rect){x+32,y+17,8,8},4,BLUE);
            label((SDL_Rect){x+57,y,w-88,42},names[order[i]],active?BLUE:INK,19,1);
            if(hit(r))update_set(order[i]);
        }
        desk_card(x,342,w,165,"Remote Desktop " RD_VERSION);
        label((SDL_Rect){x+20,391,w-40,34},update_status(),MUTED,18,1);
        if(update_pending()){
            if(button(x+20,440,244,"Скачать и установить",BLUE))update_decide(1);
            if(button(x+276,440,136,"Позже",TINT))update_decide(0);
        }else if(button(x+20,440,228,"Проверить сейчас",BLUE))update_now();
    }else if(pane==7){
        rounded((SDL_Rect){x,110,w,98},11,0x1762df);
        rounded((SDL_Rect){x+20,130,58,58},12,0xffffff);
        SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){x+30,140,38,38});
        label((SDL_Rect){x+96,123,w-116,41},"Remote Desktop",0xffffff,30,1);
        label((SDL_Rect){x+96,163,w-116,28},"VARNETH INTERACTIVE",0xe7efff,17,1);
        desk_card(x,224,w,185,"Информация о программе");
        label((SDL_Rect){x+20,269,w-40,30},"Версия " RD_VERSION,MUTED,18,1);
        label((SDL_Rect){x+20,301,w-40,30},"Издатель   ·   VARNETH INTERACTIVE",MUTED,18,1);
        if(button(x+20,345,176,"varneth.ru",TINT))desk_link("https://varneth.ru/");
        if(button(x+209,345,184,"Все версии",TINT))desk_link("https://github.com/KodKalcor/Remote-Desktop/releases");
        desk_card(x,425,w,111,"Поддержка");
        if(button(x+20,476,176,"Руководство",TINT))desk_link("https://github.com/KodKalcor/Remote-Desktop");
        if(button(x+209,476,203,"Сообщить об ошибке",TINT))desk_link("https://github.com/KodKalcor/Remote-Desktop/issues");
    }else{
        /* Reuse the password, WebDAV and network forms including their validation.
         * All three share a 400-unit coordinate system and start below y=62. */
        int h=SDL_min(height-46,780),left=x+(w-400)/2;
        if(pane==6){
            desk_card(x,110,w,309,"");
            desk_card(x,431,w,131,"");
        }else if(pane==9)desk_card(x,110,w,458,"");
        SDL_Rect area={left,46,400,h};
        SDL_RenderSetViewport(app.render,&area);
        int px=mx,py=my;
        mx-=left;my-=46;
        home(h);
        mx=px;my=py;
        SDL_RenderSetViewport(app.render,NULL);
    }
    label((SDL_Rect){x,height-50,w,34},*app.status?app.status:"Esc   ·   Вернуться к подключению",MUTED,17,1);
}
