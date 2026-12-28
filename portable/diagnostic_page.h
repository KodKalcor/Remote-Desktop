static void diagnostics_page(int h){
    header(1,"Сеть и события");
    if(pane!=12)return;
    for(int i=0;i<2;i++){
        int x=18+187*i;
        rounded((SDL_Rect){x,74,177,88},11,PAPER);
        label((SDL_Rect){x+10,81,157,31},i?"Узел 2":"Узел 1",MUTED,18,0);
        char value[64]="Нет измерений";
        int color=INK;
        if(probe)strcpy(value,"Проверка…");
        else if(measured){
            if(latency.ms[i]>=0){
                snprintf(value,sizeof(value),"%d мс",latency.ms[i]);color=GREEN;
            }else{
                strcpy(value,latency.ms[i]==-1?"Нет ответа":"Не задан");color=RED;
            }
        }
        label((SDL_Rect){x+9,110,159,40},value,color,22,0);
    }
    label((SDL_Rect){15,166,370,28},"Время подключения к узлам по TCP",MUTED,17,0);
#ifndef RD_PHONE_TEST
    if(!probe&&button(18,200,364,"Проверить связь",BLUE))probe=SDL_CreateThread(measure_network,"Network",NULL);
#endif
    label((SDL_Rect){20,251,360,35},book.history?"Локальный журнал":"Запись событий отключена",INK,21,1);
    int rows=SDL_max(1,(h-399)/52);
    events_page=SDL_min(events_page,activity.count?((int)activity.count-1)/rows:0);
    if(!activity.count)label((SDL_Rect){18,309,364,42},"Событий пока нет",MUTED,18,0);
    for(int row=0;row<rows;row++){
        unsigned index=(unsigned)(events_page*rows+row);
        if(index>=activity.count)break;
        const rd_activity_entry *e=activity.events+index;
        char date[48]="",detail[90];time_t stamp=(time_t)(e->when/1000);
        struct tm *tm=localtime(&stamp);
        if(tm)strftime(date,sizeof(date),"%d.%m.%Y %H:%M",tm);
        int y=292+row*52;
        rounded((SDL_Rect){18,y,364,49},9,PAPER);
        snprintf(detail,sizeof(detail),"%s    %s    %s",date,e->tag,e->rights&2?"Управление":e->rights&1?"Просмотр":"");
        label((SDL_Rect){28,y+1,342,23},rd_event_label(e->kind),INK,18,1);
        label((SDL_Rect){28,y+23,342,22},detail,MUTED,16,1);
    }
    if(events_page&&button(18,h-99,72,"←",TINT))events_page--;
    if(activity.count&&button(99,h-99,202,ask?"Подтвердить":"Очистить журнал",ask?RED:TINT)){
        if(ask){clear_activity();ask=0;}else ask=1;
    }
    if((events_page+1)*rows<(int)activity.count&&button(309,h-99,73,"→",TINT))events_page++;
}
