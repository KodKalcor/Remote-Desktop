static void account_page(void){
    header(1,"Профиль WebDAV");
    if(pane!=9)return;
    label((SDL_Rect){18,69,364,27},"В личную папку уйдут ID, названия, группы",MUTED,17,0);
    label((SDL_Rect){18,94,364,27},"и история. Пароли доступа останутся здесь.",MUTED,17,0);
    if(sync_thread){
        label((SDL_Rect){18,167,364,48},"Синхронизация…",BLUE,23,0);
        label((SDL_Rect){18,216,364,42},"Можно вернуться на главный экран",MUTED,18,0);
        return;
    }
    if(!*current_dav.user&&!has_vault){
        edit(8,132,"Папка WebDAV по HTTPS");
        edit(9,182,"Логин");
        edit(10,232,"Пароль приложения WebDAV");
        if(button(18,284,364,"Вставить в выбранное поле",TINT))paste_value(app.focus>=8?app.focus:8);
        toggle(333,"Сохранить в системе",&remember_dav);
        toggle(382,"Обмен каждые 15 минут",&draft_dav.automatic);
#ifndef RD_PHONE_TEST
        if(button(18,440,364,"Подключить и объединить",BLUE)){select_field(0);sync_start(1);}
#endif
    }else{
        if(*current_dav.user){
            rounded((SDL_Rect){18,138,364,88},11,PAPER);
            label((SDL_Rect){31,144,332,38},current_dav.user,INK,23,1);
            label((SDL_Rect){31,180,332,35},current_dav.folder,MUTED,17,1);
            label((SDL_Rect){18,231,364,31},has_vault?"Профиль сохранён в системе":"Только до выхода",MUTED,17,0);
#ifndef RD_PHONE_TEST
            if(toggle(270,"Обмен каждые 15 минут",&current_dav.automatic)){
                if(has_vault&&sync_save()){
                    current_dav.automatic=!current_dav.automatic;
                    strcpy(sync_message,"Не удалось сохранить режим");
                }
                sync_due=SDL_GetTicks64()+1000;
            }
            if(button(18,332,364,"Синхронизировать сейчас",BLUE))sync_start(1);
#endif
        }
#ifndef RD_PHONE_TEST
        if(button(18,414,364,ask?"Отключить на этом устройстве":"Отключить профиль",ask?RED:TINT)){
            if(!ask)ask=1;
            else{sync_unlink();ask=0;}
        }
#endif
    }
    label((SDL_Rect){15,490,370,31},sync_message,MUTED,17,0);
}
static int group_order(const void *p,const void *q){
    return strcmp(*(const char *const *)p,*(const char *const *)q);
}
static void records_page(int h,int groups){
    header(1,groups?"Группы устройств":"История сеансов");
    const char *names[RD_CONTACT_LIMIT];
    int n=0;
    if(groups){
        for(int i=0;i<RD_CONTACT_LIMIT;i++)
            if(book.people[i].id[0]&&book.people[i].group[0])names[n++]=book.people[i].group;
        qsort(names,n,sizeof(*names),group_order);
        int count=0;
        for(int i=0;i<n;i++)if(!i||strcmp(names[i],names[i-1]))names[count++]=names[i];
        n=count;
    }else n=(int)catalog.used;
    int rows=SDL_max(1,(h-181)/66);
    history_page=SDL_min(history_page,n?(n-1)/rows:0);
    label((SDL_Rect){18,69,364,32},groups?"Задайте группу в карточке устройства":"Нажмите на запись, чтобы выбрать ID",MUTED,18,0);
    if(!n)label((SDL_Rect){18,175,364,50},groups?"Групп пока нет":"Нет сохранённых сеансов",INK,22,0);
    for(int row=0;row<rows;row++){
        int i=history_page*rows+row,y=108+66*row;
        if(i>=n)break;
        SDL_Rect r={18,y,364,60};
        rounded(r,10,PAPER);
        if(groups){
            label((SDL_Rect){31,y,340,60},names[i],INK,21,1);
            if(hit(r)){strcpy(filter_group,names[i]);page=tab=0;navigate(0);break;}
        }else{
            rd_visit *v=catalog.history+i;
            char date[48]="",detail[160],id[16];format_id(id,v->id);
            time_t stamp=(time_t)(v->when/1000);
            struct tm *tm=localtime(&stamp);
            if(tm)strftime(date,sizeof(date),"%d.%m.%Y  %H:%M",tm);
            snprintf(detail,sizeof(detail),"%s    %u:%02u:%02u    %s",date,v->seconds/3600,
                     (v->seconds/60)%60,v->seconds%60,(v->access&2)?"Управление":"Просмотр");
            const rd_person *p=rd_catalog_find(&catalog,v->id);
            label((SDL_Rect){31,y+3,332,26},p&&p->name[0]?p->name:id,INK,20,1);
            label((SDL_Rect){31,y+29,332,25},detail,MUTED,16,1);
            if(hit(r)){strcpy(app.target,v->id);navigate(0);break;}
        }
    }
    if(history_page&&button(18,h-70,136,"Назад",TINT))history_page--;
    if((history_page+1)*rows<n&&button(246,h-70,136,"Далее",TINT))history_page++;
}
