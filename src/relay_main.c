/* Invitation rendezvous and opaque byte forwarding. No target addresses,
 * TLS keys, screen decoding, user accounts or durable session records. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "rd_port.h"
/* The standalone container compiles this file outside CMake. */
static_assert(__STDC_VERSION__ >= 202311L, "Compile the relay as ISO C23");
#include <stdio.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>

static int nonblocking(SOCKET s) {
    u_long nb=1;
    return ioctlsocket(s,FIONBIO,&nb);
}
static int would_block(void) {return WSAGetLastError()==WSAEWOULDBLOCK;}
static int in_progress(void) {return would_block();}
static uint64_t now_ms(void) {return GetTickCount64();}
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define closesocket close
static volatile sig_atomic_t stopping;
static void request_stop(int sig) {
    (void)sig;
    stopping=1;
}
static int nonblocking(SOCKET s) {
    if(s<0 || s>=FD_SETSIZE)return -1;
    int flags=fcntl(s,F_GETFL);
    return flags<0 ? -1 : fcntl(s,F_SETFL,flags|O_NONBLOCK);
}
static int would_block(void) {
    return errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR;
}
static int in_progress(void) {return errno==EINPROGRESS;}
static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}
#endif

#define LIMIT 60
#define HELLO 12
typedef struct endpoint {
    SOCKET socket;
    struct endpoint *peer;
    uint64_t updated;
    int from_partner, connecting, awaiting_ack;
    char hello[HELLO+1];
    size_t have,begin,end;
    char data[65536];
} endpoint;
static endpoint links[LIMIT];
static struct sockaddr_in partner;

static int parse_partner(const char *text) {
    size_t n=strcspn(text,":");
    char ip[INET_ADDRSTRLEN]={0};
    uint16_t port=RD_RELAY_PORT;
    if(!n || n>=sizeof(ip) || (text[n] && rd_pair_port(text+n+1,&port)))return -1;
    memcpy(ip,text,n);
    partner.sin_family=AF_INET;
    partner.sin_port=htons(port);
    if(inet_pton(AF_INET,ip,&partner.sin_addr)!=1 || !partner.sin_addr.s_addr)return -1;
    return 0;
}

static endpoint *add_socket(SOCKET s) {
    if(s==INVALID_SOCKET)return NULL;
    int i=0,one=1;
    while(i<LIMIT && links[i].socket!=INVALID_SOCKET)++i;
    if(i==LIMIT || nonblocking(s)) {
        closesocket(s);
        return NULL;
    }
    setsockopt(s,IPPROTO_TCP,TCP_NODELAY,(char *)&one,sizeof(one));
    memset(links+i,0,sizeof(*links));
    links[i].socket=s;
    links[i].updated=now_ms();
    return links+i;
}

static void drop(endpoint *a) {
    endpoint *b=a->peer;
    if (b) {
        b->peer=NULL;
        closesocket(b->socket);
        b->socket=INVALID_SOCKET;
    }
    a->peer=NULL;
    closesocket(a->socket);
    a->socket=INVALID_SOCKET;
}

/* Only forward to the fixed, operator-configured partner. The second relay
 * accepts F requests from that partner only and never forwards them again.
 * The remote '+' is sent back unchanged before the endpoints start TLS. */
static int forward_lookup(endpoint *client) {
    if(!partner.sin_port)return -1;
    int pending=0;
    for(int i=0;i<LIMIT;++i)
        if(links[i].socket!=INVALID_SOCKET && links[i].awaiting_ack)++pending;
    if(pending>=LIMIT/5)return -1;
    endpoint *out=add_socket(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(!out)return -1;
    if(connect(out->socket,(struct sockaddr *)&partner,sizeof(partner))) {
        if(!in_progress()) {drop(out);return -1;}
        out->connecting=1;
    }
    memcpy(out->data,client->hello,HELLO);
    out->data[3]='F';
    out->end=HELLO;
    out->awaiting_ack=1;
    out->peer=client;
    client->peer=out;
    return 0;
}

static int pair(endpoint *a) {
    if (memcmp(a->hello,"RD2",3) || strspn(a->hello+4,"0123456789ABCDEF")!=8) return -1;
    char role=a->hello[3];
    if(role=='F' && !a->from_partner)return -1;
    for (int i=0;i<LIMIT;++i) {
        endpoint *b=links+i;
        if (b==a || b->socket==INVALID_SOCKET || b->have!=HELLO ||
            (b->hello[3]!='H' && b->hello[3]!='I') ||
            memcmp(a->hello+4,b->hello+4,8)) continue;
        if ((role!='C' && role!='F') || b->peer) return -1;
        a->peer=b;
        b->peer=a;
        a->updated=b->updated=now_ms();
        a->data[a->end++]='+';
        b->data[b->end++]='+';
        return 0;
    }
    if(role=='C')return forward_lookup(a);
    if(a->hello[3]=='I') {
        a->data[a->end++]='=';
        return 0;
    }
    return a->hello[3]=='H' ? 0 : -1;
}

static int pump(endpoint *a,fd_set *reads,fd_set *writes,fd_set *errors) {
    uint64_t now=now_ms();
    if(a->awaiting_ack && now-a->updated>3500)return -1;
    if(a->connecting) {
        if(FD_ISSET(a->socket,errors))return -1;
        if(!FD_ISSET(a->socket,writes))return 0;
        int err=0;
#ifdef _WIN32
        int len=sizeof(err);
#else
        socklen_t len=sizeof(err);
#endif
        if(getsockopt(a->socket,SOL_SOCKET,SO_ERROR,(char *)&err,&len) || err)return -1;
        a->connecting=0;
    }
    if(!a->peer && a->have==HELLO && a->hello[3]=='I' && !a->end && now-a->updated>25000)
        a->data[a->end++]='*';
    if (now-a->updated > (a->peer ? 150000 : a->have==HELLO ? 300000 : 8000)) return -1;
    if (FD_ISSET(a->socket,writes) && a->end>a->begin) {
        int n=send(a->socket,a->data+a->begin,(int)(a->end-a->begin),0);
        if (n<0 && would_block()) return 0;
        if (n<=0) return -1;
        a->begin+=n;
        if (a->begin==a->end) a->begin=a->end=0;
        a->updated=now;
    }
    if (!FD_ISSET(a->socket,reads)) return 0;
    if (!a->peer) {
        if (a->have==HELLO) return -1;
        int n=recv(a->socket,a->hello+a->have,(int)(HELLO-a->have),0);
        if (n<0 && would_block()) return 0;
        if (n<=0) return -1;
        a->have+=n;
        return a->have==HELLO ? pair(a) : 0;
    }
    endpoint *b=a->peer;
    if (b->end) return 0;
    int n=recv(a->socket,b->data,sizeof(b->data),0);
    if (n<0 && would_block()) return 0;
    if (n<=0) return -1;
    if(a->awaiting_ack && b->data[0]!='+')return -1;
    a->awaiting_ack=0;
    b->end=n;
    a->updated=b->updated=now;
    return 0;
}

int main(int argc,char **argv) {
#ifdef RD_VERSION
    if(argc==2&&!strcmp(argv[1],"--version")) {
        puts("rd-relay " RD_VERSION " | VARNETH INTERACTIVE | https://varneth.ru/");
        return 0;
    }
#endif
    uint16_t port=RD_RELAY_PORT;
    const char *bind_ip="0.0.0.0";
    for (int i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--loopback")) bind_ip="127.0.0.1";
        else if (!strcmp(argv[i],"--peer") && i+1<argc) {
            if(parse_partner(argv[++i]))return 2;
        }
        else if (!strcmp(argv[i],"--port") && i+1<argc) {
            if (rd_pair_port(argv[++i],&port)) return 2;
        } else {
            puts("rd-relay [--port N] [--loopback] [--peer IPv4[:port]]");
            return strcmp(argv[i],"--help") ? 2 : 0;
        }
    }
    if(partner.sin_port && !strcmp(bind_ip,"127.0.0.1") &&
       (partner.sin_addr.s_addr!=htonl(INADDR_LOOPBACK) || partner.sin_port==htons(port)))return 2;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2,2),&wsa)) return 1;
#else
    signal(SIGPIPE,SIG_IGN);
    signal(SIGTERM,request_stop);
    signal(SIGINT,request_stop);
#endif
    SOCKET listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(listener==INVALID_SOCKET)return 1;
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(port)};
    inet_pton(AF_INET,bind_ip,&addr.sin_addr);
    int one=1;
#ifdef _WIN32
    setsockopt(listener,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(char *)&one,sizeof(one));
#else
    setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));
#endif
    if (bind(listener,(struct sockaddr *)&addr,sizeof(addr)) || listen(listener,SOMAXCONN) ||
        nonblocking(listener)) {
        fprintf(stderr,"Cannot listen on %s:%u\n",bind_ip,port);
        closesocket(listener);
        return 1;
    }
    printf("Remote Desktop relay on %s:%u. Ctrl+C to stop.\n",bind_ip,port);
    fflush(stdout);
    for (int i=0;i<LIMIT;++i) links[i].socket=INVALID_SOCKET;
    for (;;) {
#ifndef _WIN32
        if(stopping)break;
#endif
        fd_set reads,writes,errors;
        FD_ZERO(&reads);
        FD_ZERO(&writes);
        FD_ZERO(&errors);
        FD_SET(listener,&reads);
        SOCKET highest=listener;
        for (int i=0;i<LIMIT;++i) {
            endpoint *a=links+i;
            if (a->socket==INVALID_SOCKET) continue;
            if(a->socket>highest)highest=a->socket;
            if(a->connecting) FD_SET(a->socket,&errors);
            else if (!a->peer || (!a->peer->end && !a->peer->awaiting_ack)) FD_SET(a->socket,&reads);
            if (a->end) FD_SET(a->socket,&writes);
        }
        struct timeval tv={1,0};
        if (select((int)highest+1,&reads,&writes,&errors,&tv)<0) {
#ifndef _WIN32
            if(errno==EINTR)continue;
#endif
            break;
        }
        for (int i=0;i<LIMIT;++i) {
            endpoint *a=links+i;
            if (a->socket!=INVALID_SOCKET && pump(a,&reads,&writes,&errors)) drop(a);
        }
        if (FD_ISSET(listener,&reads)) {
            struct sockaddr_in source={0};
#ifdef _WIN32
            int len=sizeof(source);
#else
            socklen_t len=sizeof(source);
#endif
            endpoint *a=add_socket(accept(listener,(struct sockaddr *)&source,&len));
            if(a)a->from_partner=partner.sin_port && source.sin_addr.s_addr==partner.sin_addr.s_addr;
        }
    }
    closesocket(listener);
#ifdef _WIN32
    WSACleanup();
#else
    if(stopping)return 0;
#endif
    return 1;
}
