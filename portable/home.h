static Uint32 page_change;
static int slide_from;
static void navigate(int p) {
    if(pane!=p){page_change=SDL_GetTicks();slide_from=(p==0?-1:1);}
    if(pane==9&&p!=9){
        mbedtls_platform_zeroize(&draft_dav,sizeof(draft_dav));
        if(!*current_dav.user)remember_dav=0;
    }
    select_field(0);pane=p;guide=ask=0;app.personal=0;
    mbedtls_platform_zeroize(app.pass,sizeof(app.pass));
    mbedtls_platform_zeroize(newpass,sizeof(newpass));mbedtls_platform_zeroize(repeat,sizeof(repeat));
    app.status[0]=0;
}
static void receive_connection(void) {
    navigate(0);app.hosting=1;
    strcpy(app.status,"Регистрация ID...");
    if(rd_code(&app))stop("Не удалось создать пароль");
#ifdef __IPHONEOS__
    else if((broadcasting=broadcast_start(&app))) {
        app.state=DIAL;app.started=SDL_GetTicks();
        strcpy(app.status,"Запустите трансляцию в системном окне");
    }
#endif
    else if(rd_open(&app))stop("Ошибка регистрации");
}
static void paste_value(int field_id) {
    char *value=SDL_GetClipboardText();
    if(value){select_field(field_id);typed(value);SDL_free(value);}
}
static void header(int inner,const char *s) {
#ifndef RD_PHONE
    if(pane==6||pane==9||pane==12)return; /* Desktop navigation owns the title. */
#endif
    box((SDL_Rect){0,0,400,62},PAPER);
    if(inner) {
        color(BLUE);
        glyph_line(19,31,38,31);
        glyph_line(19,31,28,22);
        glyph_line(19,31,28,40);
        if(hit((SDL_Rect){0,3,56,56}))navigate(0);
    } else {
        for(int i=0;i<3;i++)box((SDL_Rect){19,24+i*7,20,2},INK);
        SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){92,15,32,32});
        if(hit((SDL_Rect){0,3,56,56}))navigate(1);
    }
    label((SDL_Rect){inner?55:132,0,inner?320:202,62},s,INK,25,1);
    if(!inner) {
        rounded((SDL_Rect){354,20,22,22},11,app.hosting?GREEN:BLUE);
        label((SDL_Rect){354,18,22,24},"i",ACCENT_TEXT,20,0);
        if(hit((SDL_Rect){340,0,60,62}))navigate(3);
    }
}
static void profile(int index,int y) {
    int *setting=index<0?&book.quality:&book.people[index].quality;
    const char *names[]={"Скорость","Баланс","Качество"};
    for(int i=0;i<3;i++)
        if(button(18+i*123,y,117,names[i],*setting==i?BLUE:TINT)){*setting=i;library(1);}
}
static int option_switch(int y,const char *s,int *value) {
    SDL_Rect r={18,y,364,46};
    rounded(r,9,PAPER);
    label((SDL_Rect){31,y,278,46},s,INK,19,1);
    rounded((SDL_Rect){319,y+10,47,26},13,*value?BLUE:LINE);
    rounded((SDL_Rect){*value?343:322,y+13,20,20},10,0xffffff);
    if(hit(r)){*value=!*value;return 1;}return 0;
}
static int toggle(int y,const char *s,int *value) {
    if(!option_switch(y,s,value))return 0;
    library(1);return 1;
}
static void password_fields(int y) {
    edit(2,y,"Одноразовый или постоянный пароль");
    if(button(20,y+52,232,"Войти по паролю",BLUE)){
        if(*app.pass)connect_now();else select_field(2);
    }
    if(button(261,y+52,119,"Вставить",TINT))paste_value(2);
    /* A 16-character personal password can also look like a one-time code. */
    if(app.personal||!rd_normalize_temporary(app.pass,NULL))
        option_switch(y+104,"Считать пароль постоянным",&app.personal);
}
static void contacts(int h) {
    const char *titles[]={"Все","Избранные","Недавние"};
    int widths[]={58,117,112},x=14;
    for(int i=0;i<3;i++) {
        SDL_Rect r={x,302,widths[i],44};
        label(r,titles[i],tab==i?BLUE:MUTED,19,0);
        if(i==tab)box((SDL_Rect){x+7,344,widths[i]-14,3},BLUE);
        if(hit(r)){tab=*filter_group?0:i;filter_group[0]=0;page=0;}x+=widths[i];
    }
    for(int i=0;i<(book.layout?3:4);i++)
        rounded((SDL_Rect){347+(book.layout?0:(i%2)*11),315+(book.layout?i*6:(i/2)*11),book.layout?20:8,book.layout?3:8},1,MUTED);
    if(hit((SDL_Rect){326,302,60,44})){book.layout=!book.layout;page=0;library(1);}
    int ids[RD_CONTACT_LIMIT],n=0;
    if(*filter_group){
        rounded((SDL_Rect){15,302,295,44},10,BLUE);
        label((SDL_Rect){27,302,272,44},filter_group,ACCENT_TEXT,18,1);
        label((SDL_Rect){265,302,42,44},"×",ACCENT_TEXT,24,0);
    }
    for(int i=0;i<RD_CONTACT_LIMIT;i++)if(*book.people[i].id&&
        (!*filter_group||!strcmp(filter_group,book.people[i].group))&&
        (tab!=1||book.people[i].star)&&(tab!=2||(book.history&&book.people[i].visit)))ids[n++]=i;
    int rows=SDL_max(1,(h-452)/(book.layout?64:112)),cols=book.layout?1:2,cap=rows*cols;
    page=SDL_min(page,n?(n-1)/cap:0);
    if(!n) {
        rounded((SDL_Rect){18,362,364,98},13,PAPER);
        label((SDL_Rect){29,369,338,36},tab==1?"Избранные устройства":"Подключитесь по ID",INK,22,0);
        label((SDL_Rect){28,405,340,36},tab==1?"Нажмите звезду на карточке устройства":"Здесь появятся сохранённые устройства",MUTED,17,0);
    }
    for(int i=0;i<cap&&i+cap*page<n;i++) {
        int idx=ids[page*cap+i];Contact *c=book.people+idx;
        int x=18+(i%cols)*187,y=360+(i/cols)*(book.layout?64:112);
        SDL_Rect r={x,y,book.layout?364:177,book.layout?56:102};
        rounded(r,11,PAPER);
        if(book.preview) {
            SDL_Rect icon={x+12,y+11,34,34};
            SDL_RenderCopy(app.render,logo,NULL,&icon);
        }
        char id[16];format_id(id,c->id);
        int dx=book.layout?(book.preview?57:13):12;
        int grouped=*c->group!=0;
        label((SDL_Rect){x+dx,y+(book.layout?4:48),r.w-dx-(book.layout?50:9),grouped?24:42},*c->alias?c->alias:id,INK,21,1);
        if(grouped)label((SDL_Rect){x+dx,y+(book.layout?27:72),r.w-dx-(book.layout?50:9),22},c->group,MUTED,16,1);
        star(x+r.w-25,y+25,c->star);
        if(hit((SDL_Rect){x+r.w-47,y,47,49}))edit_contact(c,c->alias,c->group,!c->star,0);
        if(hit(r)){chosen=idx;strcpy(app.target,c->id);strcpy(alias,c->alias);strcpy(group,c->group);navigate(5);}
    }
    if(n>cap) {
        if(page&&button(18,h-92,115,"Назад",TINT))page--;
        if((page+1)*cap<n&&button(265,h-92,117,"Далее",TINT))page++;
    }
}
#include "account_page.h"
#include "diagnostic_page.h"
static void home(int h) {
    char id[16];format_id(id,app.id);
    if(pane==0||pane==1) {
        int drawer=pane==1,pressed=click;
        if(drawer)click=0;
        header(0,"Remote Desktop");
        edit(1,74,"Введите удалённый ID");
        if(button(20,126,148,"Подключиться",BLUE))connect_now();
        if(button(175,126,115,"По паролю",TINT)){
            if(strlen(app.target)==9&&strcmp(app.target,app.id))navigate(4);
            else strcpy(app.status,"Проверьте ID удалённого устройства");
        }
        if(button(297,126,83,"Вставить",TINT))paste_value(1);
        label((SDL_Rect){16,178,368,25},"Ваш адрес",MUTED,18,0);
        label((SDL_Rect){34,197,332,52},id,RED,43,0);
        if(hit((SDL_Rect){30,180,340,65}))
            strcpy(app.status,SDL_SetClipboardText(app.id)?"Не удалось скопировать":"ID скопирован");
        if(button(18,252,174,"Принять сеанс",BLUE))receive_connection();
        if(button(200,252,58,"?",TINT))navigate(3);
        if(button(266,252,116,"Поделиться",TINT)) {
#ifdef __ANDROID__
            share_id(app.id);
#else
            strcpy(app.status,SDL_SetClipboardText(app.id)?"Не удалось скопировать":"ID скопирован");
#endif
        }
        contacts(h);
        if(drawer) {
            click=pressed;
            SDL_SetRenderDrawBlendMode(app.render,SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(app.render,5,21,40,130);SDL_RenderFillRect(app.render,&(SDL_Rect){0,0,400,h});
            box((SDL_Rect){0,0,294,h},PAPER);
            SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){21,31,42,42});
            label((SDL_Rect){75,28,208,46},"Remote Desktop",INK,25,1);
            const char *items[]={"Мои устройства","Избранные","История сеансов","Группы устройств","Профиль WebDAV","Настройки","Пароль и доступ","Как подключиться","О программе","Сеть и события","Выход"};
            for(int i=0;i<11;i++){
                int step=SDL_min(52,(h-92)/11);
                SDL_Rect r={12,86+step*i,270,step-1};
                if(i==0)rounded(r,10,TINT);
                label((SDL_Rect){27,r.y,240,r.h},items[i],i==0?BLUE:i==10?RED:INK,21,1);
                if(hit(r)) {
                    if(i<2){tab=i;page=0;filter_group[0]=0;navigate(0);}
                    else if(i==10)running=0;
                    else if(i==9){events_page=0;navigate(12);}
                    else {history_page=0;navigate(i==2?10:i==3?11:i==4?9:i==5?2:i==6?6:i==7?3:7);}
                }
            }
            if(click)navigate(0);
        }
    } else if(pane==2) {
        header(1,"Настройки");
        label((SDL_Rect){21,74,354,33},"Изображение и скорость",MUTED,19,1);
        profile(-1,115);
        toggle(163,"Качество для каждого устройства",&book.per_device);
        toggle(211,"Сохранять историю и события",&book.history);
        toggle(259,"Показывать значки устройств",&book.preview);
        if(button(18,309,175,"Пароль и доступ",TINT))navigate(6);
#ifndef RD_PHONE_TEST
        if(button(200,309,182,"Обновления",BLUE))navigate(8);
#endif
#ifdef __ANDROID__
        if(button(18,359,364,touch_available()?"Управление включено в Android":"Настроить управление с ПК",TINT))touch_settings();
#endif
        int clear_y=359;
#ifdef __ANDROID__
        clear_y=409;
#endif
        int former=night;
        toggle(clear_y+49,"Тёмная тема",&night);
        if(night!=former)appearance(1);
        if(button(18,clear_y,364,ask?"Подтвердить очистку":"Очистить историю сеансов",ask?RED:TINT)){
            if(ask){
                clear_visits();ask=0;
            }else ask=1;
        }
    } else if(pane==3) {
        header(1,"Как подключиться");
        const char *titles[]={"Ваш адрес","Удалённое устройство","Проверка запроса"};
        const char *tips[]={"Нажмите «Принять сеанс» на своём устройстве.","Введите ID другого устройства на главном экране.","Сверьте код с собеседником перед показом."};
        const char *more[]={"Передайте собеседнику свой ID.","Нажмите «Подключиться» и дождитесь ответа.","С паролем можно войти, пока ждёте ответа."};
        rounded((SDL_Rect){18,103,364,244},16,PAPER);
        SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){170,123,60,60});
        label((SDL_Rect){25,193,350,48},titles[guide],INK,27,0);
        label((SDL_Rect){32,247,336,32},tips[guide],MUTED,18,0);
        label((SDL_Rect){32,278,336,32},more[guide],MUTED,18,0);
        for(int i=0;i<3;i++)rounded((SDL_Rect){178+i*18,361,9,9},4,i==guide?BLUE:LINE);
        if(button(18,396,364,guide==2?"Готово":"Далее",BLUE)){if(++guide==3)navigate(0);}
    } else if(pane==4) {
        format_id(id,app.target);header(1,"Подключение");
        label((SDL_Rect){15,83,370,52},id,INK,32,0);
        if(button(18,149,364,"Запросить доступ у владельца",BLUE)){
            mbedtls_platform_zeroize(app.pass,sizeof(app.pass));connect_now();
        }
        label((SDL_Rect){18,211,364,32},"Или войдите по паролю",MUTED,19,0);
        password_fields(253);
    } else if(pane==5) {
        Contact *c=book.people+chosen;
        format_id(id,c->id);header(1,id);
        edit(4,77,"Название устройства");
        edit(7,128,"Группа, например «Офис»");
        if(button(20,181,360,c->star?"Убрать из избранного":"В избранное",TINT))
            edit_contact(c,c->alias,c->group,!c->star,0);
        if(book.per_device)profile(chosen,235);
        if(button(20,299,360,"Сохранить",BLUE)&&!edit_contact(c,alias,group,c->star,0))navigate(0);
        if(button(20,353,360,"Подключиться",TINT)&&!edit_contact(c,alias,group,c->star,0))navigate(4);
        if(button(20,419,360,ask?"Подтвердить удаление":"Удалить устройство",RED)){
            if(!ask)ask=1;
            else if(!edit_contact(c,"","",0,1))navigate(0);
        }
    } else if(pane==12){
        diagnostics_page(h);
    } else if(pane==9){
        account_page();
    } else if(pane==10||pane==11){
        records_page(h,pane==11);
    } else if(pane==6) {
        header(1,"Пароль и доступ");
        label((SDL_Rect){20,83,360,36},"Постоянный пароль",INK,24,1);
        label((SDL_Rect){20,119,360,32},"От 8 символов без учёта пробелов",MUTED,18,1);
        edit(5,157,"Новый пароль");edit(6,209,"Повторите пароль");
        if(button(20,266,360,"Установить пароль",BLUE)) {
            if(!rd_personal_valid(newpass)||strcmp(newpass,repeat))strcpy(app.status,"Проверьте длину и совпадение паролей");
            else if(change_password(newpass))strcpy(app.status,"Не удалось сохранить пароль");
            else {navigate(0);strcpy(app.status,"Постоянный пароль установлен");}
        }
        if(button(20,318,360,"Удалить постоянный пароль",TINT)){
            int rc=change_password(NULL);navigate(0);strcpy(app.status,rc?"Пароль не удалён":"Постоянный пароль удалён");
        }
#ifdef RD_PHONE
        const int permission_y=378;
#else
        const int permission_y=392;
#endif
        if(option_switch(permission_y,"Всегда спрашивать разрешение",&confirm_password)){
            if(save_private("login.mode",confirm_password?"1":"0",1)){
                confirm_password=!confirm_password;
                strcpy(app.status,"Не удалось сохранить настройку");
            }else strcpy(app.status,"Настройка сохранена");
        }
        label((SDL_Rect){17,permission_y+53,366,30},confirm_password?"Для любого входа нужно ваше согласие.":
            "С любым из паролей вход автоматический.",MUTED,18,0);
        label((SDL_Rect){17,permission_y+83,366,30},"Одноразовый пароль тоже работает.",MUTED,18,0);
#ifndef RD_PHONE_TEST
    } else if(pane==8){
        header(1,"Обновления");
        label((SDL_Rect){20,76,360,32},"Remote Desktop " RD_VERSION,INK,23,1);
        label((SDL_Rect){20,117,356,32},update_status(),MUTED,18,1);
#if defined(__IPHONEOS__)
        label((SDL_Rect){20,170,358,38},"Установка через Apple требует подписи.",INK,17,1);
        if(button(18,235,364,"Сообщать о новых версиях",update_mode()==0?BLUE:TINT))update_set(0);
        if(button(18,291,364,"Проверять только вручную",update_mode()==2?BLUE:TINT))update_set(2);
#else
        const char *modes[]={"Спросить до загрузки","Установить автоматически","Проверять только вручную"};
        for(int i=0;i<3;i++)
            if(button(18,163+55*i,364,modes[i],update_mode()==i?BLUE:TINT))update_set(i);
#ifdef __ANDROID__
        label((SDL_Rect){18,329,364,31},"Android может запросить разрешение.",MUTED,18,0);
#else
        label((SDL_Rect){18,329,364,31},"Приложение перезапустится после сеанса.",MUTED,17,0);
#endif
#endif
        if(update_pending()){
#ifdef __IPHONEOS__
            if(button(18,383,364,"Открыть выпуск на GitHub",BLUE))update_decide(1);
#else
            if(button(18,383,364,"Скачать и установить",BLUE))update_decide(1);
#endif
            if(button(18,441,364,"Позже",TINT))update_decide(0);
        }else if(button(18,383,364,"Проверить сейчас",BLUE))update_now();
        if(pane!=8&&update_pending())update_decide(0);
#endif
    } else {
        header(1,"О программе");
        SDL_RenderCopy(app.render,logo,NULL,&(SDL_Rect){160,107,80,80});
        label((SDL_Rect){20,218,360,38},"Remote Desktop " RD_VERSION,INK,27,0);
        label((SDL_Rect){20,274,360,40},"Для подключения нужны ID и разрешение.",MUTED,18,0);
        label((SDL_Rect){20,316,360,40},"Содержимое экрана видно участнику сеанса.",MUTED,17,0);
        label((SDL_Rect){20,355,360,29},"VARNETH INTERACTIVE   ·   varneth.ru",BLUE,18,0);
        if(hit((SDL_Rect){20,355,360,32}))SDL_OpenURL("https://varneth.ru/");
        if(button(18,390,364,"Как подключиться",BLUE))navigate(3);
        if(button(18,443,364,"Сеть и события",TINT))navigate(12);
    }
}
