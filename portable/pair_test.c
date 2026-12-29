/* CI only. No desktop, input injection, real profiles or public relays. */
#include "portable.h"
#include "rd_pair.h"
#include <unistd.h>
static int hello,received,ack;
enum { DIRECT, ASK, SWITCH_TEMP, SWITCH_PERSONAL, WRONG_PASSWORD, WRONG_CHANNEL };
static const char personal[]="Сеанс-42";
int rd_receive(App *a,int type,const unsigned char *p,unsigned n) {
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
static int session(int scenario) {
    hello=received=ack=0;
    App host={.hosting=1,.id="198765432"},client={.target="198765432"};
    if(rd_code(&host))return 1;
    char temporary[17];
    memcpy(temporary,host.pass,sizeof(temporary));
    if(scenario==DIRECT)strcpy(client.pass,temporary);
    if(rd_open(&host))return 2;
    unsigned start=SDL_GetTicks();
    while(!host.registered) {
        if(rd_poll(&host)||SDL_GetTicks()-start>12000)return 3;
        SDL_Delay(5);
    }
    if(rd_open(&client))return 4;
    int switched=0,rejected=0;
    while(!ack&&SDL_GetTicks()-start<12000) {
        int rc=rd_poll(&host);
        if(rc||rd_poll(&client)){
            if((scenario==WRONG_CHANNEL||scenario==WRONG_PASSWORD)&&switched&&
               (scenario==WRONG_CHANNEL||client.redial)&&!host.password_login&&
               !received&&client.state!=ACTIVE){rejected=1;break;}
            return 5;
        }
        if(hello&&host.state==APPROVE&&client.state==WAIT) {
            if(host.method!=client.method)return 8;
            if(!rd_supports_displays(&host)||!rd_supports_displays(&client))return 8;
            if(host.method==RD_REQUEST) {
                if(switched||scenario==DIRECT||!host.comparison[0]||strcmp(host.comparison,client.comparison)||
                   host.password_login||!client.can_switch||!host.can_switch)return 9;
                if(scenario!=ASK){
                    switched=1;hello=0;
                    if(scenario==WRONG_CHANNEL) {
                        if(rd_send(&client,RD_MSG_PASSWORD_LOGIN,NULL,0))return 11;
                    } else {
                        client.personal=scenario==SWITCH_PERSONAL;
                        strcpy(client.pass,client.personal?personal:temporary);
                        if(scenario==WRONG_PASSWORD)client.pass[0]=client.pass[0]=='A'?'B':'A';
                        client.switch_pending=1;
                        if(rd_send(&client,RD_MSG_SWITCH_LOGIN,NULL,0))return 12;
                    }
                    continue;
                }
            } else {
                if(!host.password_login){SDL_Delay(5);continue;}
                if(host.method!=(scenario==SWITCH_PERSONAL?RD_PERSONAL:RD_TEMPORARY)||
                   *client.pass||*host.pass||*host.comparison||*client.comparison||
                   host.redial!=switched||client.redial!=switched||
                   (scenario!=DIRECT&&!switched)||scenario>=WRONG_PASSWORD)return 13;
            }
            unsigned char mode=1,frame[128*1024];
            for(unsigned i=0;i<sizeof(frame);++i)frame[i]=i*13;
            if(rd_send(&host,RD_MSG_ACCESS,&mode,1)||rd_send(&host,RD_MSG_SCREEN_FRAME,frame,sizeof(frame)))return 6;
            host.state=ACTIVE;
        }
        SDL_Delay(5);
    }
    rd_end(&client);rd_end(&host);
    if(scenario>=WRONG_PASSWORD)return rejected?0:14;
    if(!ack||!received||((scenario==SWITCH_TEMP||scenario==SWITCH_PERSONAL)&&!switched))return 7;
    puts("RD2 ID lookup, TLS, access, fragmented payload and ACK passed");
    return 0;
}
int main(void) {
    char root[]="/tmp/rd-pair-XXXXXX";
    if(!mkdtemp(root)||setenv("XDG_DATA_HOME",root,1)||SDL_Init(SDL_INIT_TIMER))return 15;
    char *dir=SDL_GetPrefPath("KodKalcor","RemoteDesktop");
    char path[2048];
    unsigned char key[16];
    if(!dir||strncmp(dir,root,strlen(root))||snprintf(path,sizeof(path),"%saccess.v1",dir)>=(int)sizeof(path)||
       rd_personal_key("198765432",personal,key))return 16;
    FILE *f=fopen(path,"wb");
    if(!f||fwrite(key,1,16,f)!=16||fclose(f))return 17;
    mbedtls_platform_zeroize(key,sizeof(key));
    int result=0;
    for(int i=DIRECT;i<=WRONG_CHANNEL;++i){
        result=session(i);
        if(result){fprintf(stderr,"pair scenario %d failed at %d\n",i,result);break;}
        printf("Pair scenario %d passed\n",i);
    }
    unlink(path);rmdir(dir);SDL_free(dir);
    snprintf(path,sizeof(path),"%s/KodKalcor",root);rmdir(path);rmdir(root);
    SDL_Quit();
    return result;
}
