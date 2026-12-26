/* Invitation rendezvous and opaque byte forwarding. No target addresses,
 * TLS keys, screen decoding, user accounts or durable session records. */
#include "rd_session.h"
#include <ws2tcpip.h>
#include <stdio.h>
#include <string.h>

#define LIMIT 60
#define HELLO 12
typedef struct link {
    SOCKET socket;
    struct link *peer;
    ULONGLONG updated;
    char hello[HELLO+1];
    size_t have,begin,end;
    char data[65536];
} link;
static link links[LIMIT];

static void drop(link *a) {
    link *b=a->peer;
    if (b) {
        b->peer=NULL;
        closesocket(b->socket);
        b->socket=INVALID_SOCKET;
    }
    a->peer=NULL;
    closesocket(a->socket);
    a->socket=INVALID_SOCKET;
}

static int pair(link *a) {
    if (memcmp(a->hello,"RD2",3) || strspn(a->hello+4,"0123456789ABCDEF")!=8) return -1;
    for (int i=0;i<LIMIT;++i) {
        link *b=links+i;
        if (b==a || b->socket==INVALID_SOCKET || b->have!=HELLO ||
            memcmp(a->hello+4,b->hello+4,8)) continue;
        if (a->hello[3]!='C' || b->peer || (b->hello[3]!='H' && b->hello[3]!='I')) return -1;
        a->peer=b;
        b->peer=a;
        a->updated=b->updated=GetTickCount64();
        a->data[a->end++]='+';
        b->data[b->end++]='+';
        return 0;
    }
    if(a->hello[3]=='I') {
        a->data[a->end++]='=';
        return 0;
    }
    return a->hello[3]=='H' ? 0 : -1;
}

static int pump(link *a,fd_set *reads,fd_set *writes) {
    ULONGLONG now=GetTickCount64();
    if(!a->peer && a->have==HELLO && a->hello[3]=='I' && !a->end && now-a->updated>25000)
        a->data[a->end++]='*';
    if (now-a->updated > (a->peer ? 150000 : a->have==HELLO ? 300000 : 8000)) return -1;
    if (FD_ISSET(a->socket,writes) && a->end>a->begin) {
        int n=send(a->socket,a->data+a->begin,(int)(a->end-a->begin),0);
        if (n<0 && WSAGetLastError()==WSAEWOULDBLOCK) return 0;
        if (n<=0) return -1;
        a->begin+=n;
        if (a->begin==a->end) a->begin=a->end=0;
        a->updated=now;
    }
    if (!FD_ISSET(a->socket,reads)) return 0;
    if (!a->peer) {
        if (a->have==HELLO) return -1;
        int n=recv(a->socket,a->hello+a->have,(int)(HELLO-a->have),0);
        if (n<=0) return -1;
        a->have+=n;
        return a->have==HELLO ? pair(a) : 0;
    }
    link *b=a->peer;
    if (b->end) return 0;
    int n=recv(a->socket,b->data,sizeof(b->data),0);
    if (n<0 && WSAGetLastError()==WSAEWOULDBLOCK) return 0;
    if (n<=0) return -1;
    b->end=n;
    a->updated=b->updated=now;
    return 0;
}

int main(int argc,char **argv) {
    WSADATA wsa;
    uint16_t port=21118;
    const char *bind_ip="0.0.0.0";
    for (int i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--loopback")) bind_ip="127.0.0.1";
        else if (!strcmp(argv[i],"--port") && i+1<argc) {
            if (rd_pair_port(argv[++i],&port)) return 2;
        } else {
            puts("rd-relay [--port N] [--loopback]");
            return strcmp(argv[i],"--help") ? 2 : 0;
        }
    }
    if (WSAStartup(MAKEWORD(2,2),&wsa)) return 1;
    SOCKET listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(port)};
    inet_pton(AF_INET,bind_ip,&addr.sin_addr);
    int one=1;
    setsockopt(listener,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(char *)&one,sizeof(one));
    u_long nb=1;
    if (bind(listener,(SOCKADDR *)&addr,sizeof(addr)) || listen(listener,SOMAXCONN) ||
        ioctlsocket(listener,FIONBIO,&nb)) {
        fprintf(stderr,"Cannot listen on %s:%u\n",bind_ip,port);
        return 1;
    }
    printf("Remote Desktop relay on %s:%u. Ctrl+C to stop.\n",bind_ip,port);
    for (int i=0;i<LIMIT;++i) links[i].socket=INVALID_SOCKET;
    for (;;) {
        fd_set reads,writes;
        FD_ZERO(&reads);
        FD_ZERO(&writes);
        FD_SET(listener,&reads);
        for (int i=0;i<LIMIT;++i) {
            link *a=links+i;
            if (a->socket==INVALID_SOCKET) continue;
            if (!a->peer || !a->peer->end) FD_SET(a->socket,&reads);
            if (a->end) FD_SET(a->socket,&writes);
        }
        struct timeval tv={1,0};
        if (select(0,&reads,&writes,NULL,&tv)<0) break;
        for (int i=0;i<LIMIT;++i) {
            link *a=links+i;
            if (a->socket!=INVALID_SOCKET && pump(a,&reads,&writes)) drop(a);
        }
        if (FD_ISSET(listener,&reads)) {
            SOCKET s=accept(listener,NULL,NULL);
            if (s==INVALID_SOCKET) continue;
            int i=0;
            while (i<LIMIT && links[i].socket!=INVALID_SOCKET) ++i;
            if (i==LIMIT || ioctlsocket(s,FIONBIO,&nb)) { closesocket(s); continue; }
            setsockopt(s,IPPROTO_TCP,TCP_NODELAY,(char *)&one,sizeof(one));
            memset(links+i,0,sizeof(*links));
            links[i].socket=s;
            links[i].updated=GetTickCount64();
        }
    }
    closesocket(listener);
    WSACleanup();
    return 1;
}
