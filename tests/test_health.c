#include "rd_health.h"
#include "rd_activity.h"
#include <stdio.h>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
typedef int SOCKET;
#define closesocket close
#define INVALID_SOCKET (-1)
#endif
#define CHECK(v) do{if(!(v)){fprintf(stderr,"%s failed at %d\n",#v,__LINE__);return 1;}}while(0)
int main(void){
#ifdef _WIN32
    WSADATA data;CHECK(WSAStartup(MAKEWORD(2,2),&data)==0);
#endif
    SOCKET receivers[2];
    rd_health sample={0};
    for(int i=0;i<2;i++){
        struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=0};
        addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
#ifdef _WIN32
        int size=sizeof(addr);
#else
        socklen_t size=sizeof(addr);
#endif
        receivers[i]=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        CHECK(receivers[i]!=INVALID_SOCKET);
        CHECK(!bind(receivers[i],(struct sockaddr *)&addr,sizeof(addr)));
        CHECK(!getsockname(receivers[i],(struct sockaddr *)&addr,&size));
        strcpy(sample.host[i],"127.0.0.1");sample.port[i]=ntohs(addr.sin_port);
    }
    CHECK(!listen(receivers[0],3));
    rd_health_measure(&sample);
    CHECK(sample.ms[0]>=0&&sample.ms[1]==-1);
    SOCKET accepted=accept(receivers[0],NULL,NULL);
    char ch;
    CHECK(accepted!=INVALID_SOCKET&&recv(accepted,&ch,1,0)==0);
    closesocket(accepted);
    sample.host[0][0]=0;
    CHECK(!listen(receivers[1],3));
    rd_health_measure(&sample);
    CHECK(sample.ms[0]==-2&&sample.ms[1]>=0);
    closesocket(receivers[0]);closesocket(receivers[1]);
#ifdef _WIN32
    WSACleanup();
#endif
    rd_activity log={0};
    for(int i=0;i<200;i++)rd_activity_push(&log,RD_EVENT_REQUEST,1,0,"123456789");
    CHECK(rd_activity_valid(&log)&&log.count==RD_EVENT_LIMIT);
    rd_activity_push(&log,RD_EVENT_AGENT_DENY,1,3,"sensitive text");
    CHECK(!*log.events[0].tag&&log.events[0].kind==RD_EVENT_AGENT_DENY);
    puts("Relay handshake, offline/unset states and private event schema passed.");
    return 0;
}
