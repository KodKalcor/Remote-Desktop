#include "rd_health.h"
#include "rd_activity.h"

static rd_activity activity;
static int events_page;
static int previous_state;
static void load_activity(void){
    char path[2048];
    if(profile_path(path,"activity.v1"))return;
    FILE *f=fopen(path,"rb");
    if(!f)return;
    if(fread(&activity,1,sizeof(activity),f)!=sizeof(activity)||!rd_activity_valid(&activity))
        memset(&activity,0,sizeof(activity));
    fclose(f);
}
static void activity_note(enum rd_event event){
    if(!book.history)return;
    rd_activity_push(&activity,event,(unsigned)app.access&63,0,app.hosting?NULL:app.target);
    save_private("activity.v1",&activity,sizeof(activity));
}
static void observe_session(void){
    if(app.state==previous_state)return;
    if(app.state==APPROVE)activity_note(RD_EVENT_REQUEST);
    if(app.state==ACTIVE)activity_note(app.hosting?RD_EVENT_ACCEPT:RD_EVENT_CONNECT);
    previous_state=app.state;
}
static void clear_activity(void){
    activity=(rd_activity){.version=1};
    events_page=0;
    if(save_private("activity.v1",&activity,sizeof(activity)))strcpy(app.status,"Не удалось очистить журнал");
    else strcpy(app.status,"Локальный журнал очищен");
}
static rd_health latency;
static SDL_Thread *probe;
static int measured;
#ifndef RD_PHONE_TEST
static SDL_atomic_t ready;
static int measure_network(void *ctx){
    (void)ctx;
    const char *names=RD_SERVERS;
    const char *separator=strchr(names,',');
    latency=(rd_health){0};
    if(separator&&separator-names<255&&strlen(separator+1)<255){
        memcpy(latency.host[0],names,(size_t)(separator-names));strcpy(latency.host[1],separator+1);
        latency.port[0]=latency.port[1]=21118;
        rd_health_measure(&latency);
        memset(latency.host,0,sizeof(latency.host));
    }else latency.ms[0]=latency.ms[1]=-2;
    SDL_AtomicSet(&ready,1);return 0;
}
static void probe_poll(int closing){
    if(probe&&(closing||SDL_AtomicGet(&ready))){
        SDL_WaitThread(probe,NULL);probe=NULL;
        measured=1;SDL_AtomicSet(&ready,0);
    }
}
#endif
