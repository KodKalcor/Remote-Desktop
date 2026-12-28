#include "rd_health.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET Handle;
#define BAD INVALID_SOCKET
#define finish_socket closesocket
static uint64_t millis(void){return GetTickCount64();}
static int nonblocking(Handle fd){
    u_long mode=1;return ioctlsocket(fd,FIONBIO,&mode);
}
static int pending(void){
    int e=WSAGetLastError();
    return e==WSAEWOULDBLOCK||e==WSAEINPROGRESS;
}
#else
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
typedef int Handle;
#define BAD (-1)
#define finish_socket close
static uint64_t millis(void){
    struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
    return (uint64_t)now.tv_sec*1000+now.tv_nsec/1000000;
}
static int nonblocking(Handle fd){
    return fd>=FD_SETSIZE||fcntl(fd,F_SETFL,O_NONBLOCK)<0;
}
static int pending(void){return errno==EINPROGRESS;}
#endif
void rd_health_measure(rd_health *s){
    Handle handles[2]={BAD,BAD};
    struct addrinfo hints={0},*endpoints[2]={0};
    hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;
    hints.ai_protocol=IPPROTO_TCP;
    for(int i=0;i<2;i++){
        s->ms[i]=-2;
        if(!s->host[i][0]||!s->port[i])continue;
        s->ms[i]=-1;
        char port[6];snprintf(port,sizeof(port),"%u",s->port[i]);
        if(getaddrinfo(s->host[i],port,&hints,endpoints+i))endpoints[i]=NULL;
    }
    uint64_t start=millis();
    for(int i=0;i<2;i++){
        struct addrinfo *a=endpoints[i];
        if(!a)continue;
        Handle fd=socket(a->ai_family,a->ai_socktype,a->ai_protocol);
        if(fd!=BAD){
            if(nonblocking(fd))finish_socket(fd);
            else if(!connect(fd,a->ai_addr,(int)a->ai_addrlen)){
                s->ms[i]=(int)(millis()-start);finish_socket(fd);
            }else if(pending())handles[i]=fd;
            else finish_socket(fd);
        }
        freeaddrinfo(a);
    }
    while(handles[0]!=BAD||handles[1]!=BAD){
        uint64_t elapsed=millis()-start;
        if(elapsed>=3500)break;
        long remaining=(long)(3500-elapsed);
        struct timeval tv={remaining/1000,(remaining%1000)*1000};
        fd_set writable,errors;FD_ZERO(&writable);
        int limit=0;
        for(int i=0;i<2;i++)if(handles[i]!=BAD){
            FD_SET(handles[i],&writable);
#ifndef _WIN32
            if(handles[i]>=limit)limit=handles[i]+1;
#endif
        }
        errors=writable;
        if(select(limit,NULL,&writable,&errors,&tv)<=0)break;
        for(int i=0;i<2;i++){
            Handle fd=handles[i];
            if(fd==BAD||(!FD_ISSET(fd,&writable)&&!FD_ISSET(fd,&errors)))continue;
            int err=0;
#ifdef _WIN32
            int len=sizeof(err);
#else
            socklen_t len=sizeof(err);
#endif
            if(!FD_ISSET(fd,&errors)&&!getsockopt(fd,SOL_SOCKET,SO_ERROR,(char *)&err,&len)&&!err)
                s->ms[i]=(int)(millis()-start);
            finish_socket(fd);handles[i]=BAD;
        }
    }
    for(int i=0;i<2;i++)if(handles[i]!=BAD)finish_socket(handles[i]);
}
