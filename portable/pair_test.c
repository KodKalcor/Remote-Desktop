/* CI only. No desktop, input injection, profiles or public relays. */
#include "portable.h"
static int hello,received,ack;
int rd_receive(App *a,int type,const unsigned char *p,unsigned n) {
    if(type==RD_MSG_PASSWORD_LOGIN&&a->hosting&&!n)return 0;
    if(type==RD_MSG_HELLO&&!a->hosting&&!n){hello=1;return 0;}
    if(type==RD_MSG_ACCESS&&!a->hosting&&n==1&&*p==1){a->state=ACTIVE;return 0;}
    if(type==RD_MSG_SCREEN_FRAME&&!a->hosting&&a->state==ACTIVE&&n==128*1024) {
        for(unsigned i=0;i<n;++i)if(p[i]!=(unsigned char)(i*13))return -1;
        received=1;
        return rd_send(a,RD_MSG_ACK,p,4);
    }
    if(type==RD_MSG_ACK&&a->hosting&&n==4){ack=1;return 0;}
    return -1;
}
static int session(int request) {
    hello=received=ack=0;
    App host={.hosting=1,.id="198765432"},client={.target="198765432"};
    if(SDL_Init(SDL_INIT_TIMER)||rd_code(&host))return 1;
    if(!request)memcpy(client.pass,host.pass,sizeof(host.pass));
    if(rd_open(&host))return 2;
    unsigned start=SDL_GetTicks();
    while(!host.registered) {
        if(rd_poll(&host)||SDL_GetTicks()-start>12000)return 3;
        SDL_Delay(5);
    }
    if(rd_open(&client))return 4;
    while(!ack&&SDL_GetTicks()-start<25000) {
        if(rd_poll(&host)||rd_poll(&client))return 5;
        if(hello&&host.state==APPROVE) {
            if(request&&(!host.comparison[0]||strcmp(host.comparison,client.comparison)))return 9;
            if(!rd_supports_displays(&host)||!rd_supports_displays(&client))return 8;
            unsigned char mode=1,frame[128*1024];
            for(unsigned i=0;i<sizeof(frame);++i)frame[i]=i*13;
            if(rd_send(&host,RD_MSG_ACCESS,&mode,1)||rd_send(&host,RD_MSG_SCREEN_FRAME,frame,sizeof(frame)))return 6;
            host.state=ACTIVE;
        }
        SDL_Delay(5);
    }
    rd_end(&client);rd_end(&host);
    SDL_Quit();
    if(!ack||!received)return 7;
    puts("RD2 ID lookup, TLS, access, fragmented payload and ACK passed");
    return 0;
}
int main(void) {
    int r=session(0);
    if(r)return r;
    return session(1);
}
