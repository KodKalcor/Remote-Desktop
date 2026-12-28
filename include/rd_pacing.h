#ifndef RD_PACING_H
#define RD_PACING_H
#include <stdint.h>
/* ACKs arrive after the viewer has processed the frame. Measure the queue
 * above each path's recent minimum, not glass-to-glass latency. No clock sync. */
typedef struct {
    uint64_t sent[3],last_adjust,last_floor;
    unsigned floor,smoothed,level;
} rd_pacing;
static inline void rd_pacing_sent(rd_pacing *p,uint32_t seq,uint64_t now){
    p->sent[seq%3]=now;
}
static inline void rd_pacing_ack(rd_pacing *p,uint32_t seq,uint64_t now){
    uint64_t start=p->sent[seq%3];p->sent[seq%3]=0;
    if(!start||now<=start||now-start>60000)return;
    unsigned delay=(unsigned)(now-start);
    if(!p->floor||delay<p->floor||now-p->last_floor>=30000){
        p->floor=delay;p->last_floor=now;
    }
    p->smoothed=p->smoothed?(p->smoothed*3+delay+2)/4:delay;
    unsigned excess=p->smoothed>p->floor?p->smoothed-p->floor:0;
    if((excess>50||p->smoothed>280)&&now-p->last_adjust>=500){
        if(p->level<5)p->level++;
        p->last_adjust=now;
    }else if(p->level&&excess<22&&p->smoothed<190&&now-p->last_adjust>=2200){
        p->level--;p->last_adjust=now;
    }
}
static inline int rd_pacing_quality(const rd_pacing *p,int requested) {
    int adjusted=requested-(int)p->level*7;
    return requested<=36?requested:adjusted<36?36:adjusted;
}
static inline int rd_pacing_fps(const rd_pacing *p,int limit){
    int adjusted=limit*(10-(int)p->level)/10;
    return limit<=8?limit:adjusted<8?8:adjusted;
}
static inline int rd_pacing_window(const rd_pacing *p){
    return p->level>=4?1:p->level>=2?2:3;
}
#endif
