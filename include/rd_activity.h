#ifndef RD_ACTIVITY_H
#define RD_ACTIVITY_H
#include "rd_catalog.h"
#include <string.h>
/* Deliberately fixed fields. No text payloads, window titles, passwords,
 * server addresses, file paths or frame data enter the event log. */
enum rd_event {
    RD_EVENT_REQUEST=1,RD_EVENT_DENIED,RD_EVENT_BAD_LOGIN,RD_EVENT_THROTTLE,
    RD_EVENT_ACCEPT,RD_EVENT_CONNECT,RD_EVENT_PERMISSION,RD_EVENT_END,
    RD_EVENT_AGENT_ALLOW,RD_EVENT_AGENT_OFF,RD_EVENT_AGENT_OK,RD_EVENT_AGENT_DENY,
    RD_EVENT_DEVICE_BLOCK,RD_EVENT_OTP_DENY,RD_EVENT_AGENT_EXPIRE,RD_EVENT_COUNT
};
typedef struct rd_activity_entry {
    uint64_t when;
    unsigned short kind,rights,tool,reserved;
    char tag[16];
} rd_activity_entry;
#define RD_EVENT_LIMIT 128
typedef struct rd_activity {
    uint32_t version,count;
    rd_activity_entry events[RD_EVENT_LIMIT];
} rd_activity;
static inline const char *rd_event_label(unsigned kind){
    static const char *const labels[]={
        "Событие","Входящий запрос","Запрос отклонён","Ошибка входа","Пауза после ошибок входа",
        "Входящий сеанс","Исходящий сеанс","Изменены разрешения","Сеанс завершён",
        "Включён доступ ИИ","Доступ ИИ отключён","Действие ИИ выполнено","Действие ИИ отклонено",
        "Устройство отклонено","Второй фактор не принят","Запрос ИИ истёк"};
    return kind<RD_EVENT_COUNT?labels[kind]:labels[0];
}
static inline int rd_activity_valid(const rd_activity *log){
    if(log->version!=1||log->count>RD_EVENT_LIMIT)return 0;
    for(unsigned i=0;i<log->count;i++){
        const rd_activity_entry *e=log->events+i;
        if(!e->when||e->kind<=0||e->kind>=RD_EVENT_COUNT||e->rights>63||
           !memchr(e->tag,0,sizeof(e->tag))||strspn(e->tag,"0123456789ABCDEF")!=strlen(e->tag))return 0;
    }
    return 1;
}
static inline void rd_activity_push(rd_activity *log,enum rd_event kind,unsigned rights,unsigned tool,const char *tag){
    if(!rd_activity_valid(log)){memset(log,0,sizeof(*log));log->version=1;}
    if(kind<1||kind>=RD_EVENT_COUNT||rights>63)return;
    if(log->count<RD_EVENT_LIMIT)log->count++;
    memmove(log->events+1,log->events,(log->count-1)*sizeof(*log->events));
    rd_activity_entry *e=log->events;
    *e=(rd_activity_entry){.when=rd_catalog_time(),.kind=(unsigned short)kind,.rights=(unsigned short)rights,
                           .tool=(unsigned short)tool};
    if(tag&&strlen(tag)<sizeof(e->tag)&&strspn(tag,"0123456789ABCDEF")==strlen(tag))strcpy(e->tag,tag);
}
#endif
