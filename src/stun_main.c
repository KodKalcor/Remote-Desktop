/* IPv4 binding responder for Remote Desktop's ICE clients (RFC 8489).
 * No authentication database, no TURN, no destinations supplied by clients.
 * Only padded requests are handled, so a response never exceeds the request. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define closesocket close
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

static uint32_t fingerprint(const uint8_t *p,size_t n){
    uint32_t crc=0xffffffffu;
    while(n--){
        crc^=*p++;
        for(int i=0;i<8;i++)crc=(crc>>1)^(crc&1?0xedb88320u:0);
    }
    return htonl((~crc)^0x5354554eu);
}
static unsigned read16(const uint8_t *b){return (b[0]<<8)|b[1];}
static const uint8_t cookie[]={0x21,0x12,0xa4,0x42};
static int binding(const uint8_t *in,size_t n,const struct sockaddr_in *address,uint8_t out[40]){
    if(n<32||n>576||n%4||read16(in)!=1||read16(in+2)!=n-20||memcmp(in+4,cookie,4))return 0;
    int fp=0;
    for(size_t pos=20;pos<n;){
        unsigned attr=read16(in+pos),len=read16(in+pos+2);
        if(len>n-pos-4||attr<0x8000)return 0;
        if(attr==0x8028){
            uint32_t value=fingerprint(in,pos);
            if(len!=4||pos+8!=n||n<40||memcmp(in+pos+4,&value,4))return 0;
            fp=1;
        }
        pos+=4+((len+3)&~3u);
    }
    memcpy(out,in,20);
    out[0]=1;out[2]=0;out[3]=fp?20:12;
    memcpy(out+20,"\x00\x20\x00\x08\x00\x01",6);
    memcpy(out+26,&address->sin_port,2);
    memcpy(out+28,&address->sin_addr.s_addr,4);
    for(int j=0;j<2;j++)out[26+j]^=cookie[j];
    for(int j=0;j<4;j++)out[28+j]^=cookie[j];
    if(fp){
        memcpy(out+32,"\x80\x28\x00\x04",4);
        uint32_t value=fingerprint(out,32);
        memcpy(out+36,&value,4);
    }
    return fp?40:32;
}
static int allowed(uint32_t address){
    static uint16_t buckets[4096];
    static unsigned epoch,total;
#ifdef _WIN32
    unsigned sec=(unsigned)(GetTickCount64()/1000);
#else
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts))return 0;
    unsigned sec=(unsigned)ts.tv_sec;
#endif
    if(sec!=epoch){memset(buckets,0,sizeof(buckets));epoch=sec;total=0;}
    unsigned b=(address*2654435761u)>>20;
    if(total>=1200||buckets[b]>=24)return 0;
    total++;buckets[b]++;
    return 1;
}
int main(int argc,char **argv){
#ifdef RD_VERSION
    if(argc==2&&!strcmp(argv[1],"--version")) {
        puts("rd-stun " RD_VERSION " | VARNETH INTERACTIVE | https://varneth.ru/");
        return 0;
    }
#endif
    if(argc>3||(argc>1&&!strcmp(argv[1],"--help"))){
        puts("rd-stun [bind-ipv4 [port]]   default 127.0.0.1 21118");
        return argc>3?2:0;
    }
    char *end=NULL;
    long port=argc==3?strtol(argv[2],&end,10):21118;
    if(port<1024||port>65535||(end&&*end))return 2;
#ifdef _WIN32
    WSADATA env;
    if(WSAStartup(MAKEWORD(2,2),&env))return 1;
#endif
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_port=htons((uint16_t)port);
    if(inet_pton(AF_INET,argc>1?argv[1]:"127.0.0.1",&addr.sin_addr)!=1)return 2;
    SOCKET s=socket(AF_INET,SOCK_DGRAM,0);
    if(s==INVALID_SOCKET||bind(s,(struct sockaddr *)&addr,sizeof(addr)))return 1;
    for(;;){
        struct sockaddr_in src={0};
        socklen_t slen=sizeof(src);
        uint8_t input[577],response[40];
        int n=(int)recvfrom(s,(char *)input,sizeof(input),0,(struct sockaddr *)&src,&slen);
        if(n<32||n>576||ntohs(src.sin_port)<1024||!allowed(src.sin_addr.s_addr))continue;
        int len=binding(input,n,&src,response);
        if(len)sendto(s,(const char *)response,len,0,(struct sockaddr *)&src,slen);
    }
    closesocket(s);
    return 0;
}
