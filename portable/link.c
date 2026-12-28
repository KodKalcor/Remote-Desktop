/* The portable endpoints speak RD2 directly to the C Windows client.
 * A worker owns the socket until TLS has finished. The UI owns it thereafter. */
#include "portable.h"
#include "rd_pair.h"
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <netinet/tcp.h>
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>

struct Link {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
    mbedtls_ssl_config cfg;
    mbedtls_ssl_context ssl;
    SDL_Thread *worker;
    SDL_atomic_t done,stop;
    int fd, hosting;
    char id[10], pass[193];
    rd_pair keys;
    unsigned char *buf;
    unsigned have, cap;
};
static const char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
static int random_bytes(void *buf,size_t n) {
    mbedtls_entropy_context ctx;
    mbedtls_entropy_init(&ctx);
    int rc=mbedtls_entropy_func(&ctx,buf,n);
    mbedtls_entropy_free(&ctx);
    return rc;
}
#ifndef RD_BROADCAST
int rd_identity(App *a) {
    char *dir=SDL_GetPrefPath("KodKalcor","RemoteDesktop");
    if(!dir)return -1;
    char path[2048];
    snprintf(path,sizeof(path),"%sdevice.id",dir);SDL_free(dir);
    FILE *f=fopen(path,"rb");
    if(f) {
        size_t n=fread(a->id,1,9,f);fclose(f);
        return n==9 && a->id[0]!='0' && strspn(a->id,"0123456789")==9?0:-1;
    }
    uint32_t r;
    if(random_bytes(&r,4))return -1;
    snprintf(a->id,10,"%09u",100000000+r%900000000);
    f=fopen(path,"wb");
    if(!f)return -1;
    int ok=fwrite(a->id,1,9,f)==9;
    return fclose(f)||!ok?-1:0;
}
#endif
int rd_code(App *a) {
    unsigned char r[16];
    if(random_bytes(r,sizeof(r)))return -1;
    for(int i=0;i<16;++i)a->pass[i]=alphabet[r[i]&31];
    a->pass[16]=0;
    return 0;
}
static int wait_io(Link *l,short events,int timeout) {
    struct pollfd fd={.fd=l->fd,.events=events};
    for(int n=0;n<timeout && !SDL_AtomicGet(&l->stop);n+=100) {
        int r=poll(&fd,1,100);
        if(r>0)return fd.revents&events?1:-1;
        if(r<0 && errno!=EINTR)return -1;
    }
    return 0;
}
static int push(void *ctx,const unsigned char *buf,size_t len) {
    Link *l=ctx;
    int r=send(l->fd,buf,len,0);
    if(r<0 && (errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))return MBEDTLS_ERR_SSL_WANT_WRITE;
    return r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}
static int pull(void *ctx,unsigned char *buf,size_t len) {
    Link *l=ctx;
    int r=recv(l->fd,buf,len,0);
    if(r<0 && (errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))return MBEDTLS_ERR_SSL_WANT_READ;
    return r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}
static int rendezvous(Link *l) {
    static const char *volatile configured=RD_SERVERS;
    char list[64];
    snprintf(list,sizeof(list),"%s",configured);
    char *b=strchr(list,',');
    if(!b)return -1;
    *b++=0;
    const char *names[]={list,b};
    struct pollfd fds[2]={{-1,POLLOUT,0},{-1,POLLOUT,0}};
    for(int i=0;i<2;++i) {
        struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(21118)};
        if(inet_pton(AF_INET,names[i],&addr.sin_addr)!=1)continue;
        int s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP),one=1;
        if(s<0)continue;
        setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one));
        if(fcntl(s,F_SETFL,O_NONBLOCK)<0 ||
           (connect(s,(struct sockaddr*)&addr,sizeof(addr))<0 && errno!=EINPROGRESS)) {close(s);continue;}
        fds[i].fd=s;
    }
    int result=-1;
    for(int n=0;n<60 && !SDL_AtomicGet(&l->stop) && (fds[0].fd>=0||fds[1].fd>=0);n++) {
        if(poll(fds,2,100)<=0)continue;
        for(int i=0;i<2;i++) {
            if(fds[i].fd<0 || !fds[i].revents)continue;
            int err=0;socklen_t len=sizeof(err);
            l->fd=fds[i].fd;
            fds[i].fd=-1;
            char hello[13],ack=0;
            snprintf(hello,sizeof(hello),"RD2%c%08X",l->hosting?'I':'C',(unsigned)strtoul(l->id,NULL,10));
            if(!getsockopt(l->fd,SOL_SOCKET,SO_ERROR,&err,&len) && !err &&
               send(l->fd,hello,12,0)==12 && wait_io(l,POLLIN,5200)>0 &&
               recv(l->fd,&ack,1,0)==1 && ack==(l->hosting?'=':'+')) {result=0;goto done;}
            close(l->fd);l->fd=-1;
        }
    }
done:
    for(int i=0;i<2;i++)if(fds[i].fd>=0)close(fds[i].fd);
    if(result || !l->hosting)return result;
    SDL_AtomicSet(&l->done,2);
    char c=0;
    do {
        if(wait_io(l,POLLIN,65000)<=0 || recv(l->fd,&c,1,0)!=1)return -1;
    } while(c=='*');
    return c=='+'?0:-1;
}
static int start(Link *l) {
    static const int suites[]={MBEDTLS_TLS_ECDHE_PSK_WITH_CHACHA20_POLY1305_SHA256,0};
    static const unsigned char identity[]="RemoteDesktop-v2";
    int method=l->keys.method;
    if(strlen(l->id)!=9||strspn(l->id,"0123456789")!=9)return -1;
    if(method==RD_TEMPORARY && (strlen(l->pass)!=16||strspn(l->pass,alphabet)!=16))return -1;
    char salt[64];
    int n=snprintf(salt,sizeof(salt),"RemoteDesktop/ID/v1/%s",l->id);
    unsigned char key[16]={0};
    if(mbedtls_ctr_drbg_seed(&l->rng,mbedtls_entropy_func,&l->entropy,identity,sizeof(identity)-1)||
       mbedtls_ssl_config_defaults(&l->cfg,l->hosting?MBEDTLS_SSL_IS_SERVER:MBEDTLS_SSL_IS_CLIENT,
                                   MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))return -1;
    mbedtls_ssl_conf_rng(&l->cfg,mbedtls_ctr_drbg_random,&l->rng);
    mbedtls_ssl_conf_min_tls_version(&l->cfg,MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&l->cfg,MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_ciphersuites(&l->cfg,suites);
    static const char *portable[]={RD_PORT6,RD_LOGIN_PROTOCOL,RD_DISPLAY_PROTOCOL,NULL};
    const char **protocols=portable;
#ifdef RD_PHONE
    static const char *mobile[]={RD_MOBILE6,RD_PHONE_PROTOCOL,RD_PORT6,RD_LOGIN_PROTOCOL,RD_DISPLAY_PROTOCOL,NULL};
    if(!l->hosting)protocols=mobile;
#endif
    if(mbedtls_ssl_conf_alpn_protocols(&l->cfg,protocols))return -1;
    int bad=0;
    if(method==RD_TEMPORARY)
        bad=mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,(unsigned char*)l->pass,16,
            (unsigned char*)salt,n,210000,16,key);
    else if(method==RD_PERSONAL)bad=rd_personal_key(l->id,l->pass,key);
    if(l->hosting) {
        memcpy(l->keys.temporary,key,16);
        l->keys.allow_request=1;
        mbedtls_ssl_conf_psk_cb(&l->cfg,rd_select_key,&l->keys);
    } else if(!bad)bad=rd_pair_client(&l->cfg,method,key);
    mbedtls_platform_zeroize(key,sizeof(key));
    mbedtls_platform_zeroize(l->pass,sizeof(l->pass));
    if(bad || mbedtls_ssl_setup(&l->ssl,&l->cfg) || rendezvous(l))return -1;
    mbedtls_ssl_set_bio(&l->ssl,l,push,pull,NULL);
    Uint32 start=SDL_GetTicks();
    while(SDL_GetTicks()-start<8000) {
        int r=mbedtls_ssl_handshake(&l->ssl);
        if(!r)return 0;
        if(r!=MBEDTLS_ERR_SSL_WANT_READ&&r!=MBEDTLS_ERR_SSL_WANT_WRITE)return -1;
        if(wait_io(l,r==MBEDTLS_ERR_SSL_WANT_READ?POLLIN:POLLOUT,5000)<=0)return -1;
    }
    return -1;
}
int rd_supports_displays(App *a) {
    return a->link && mbedtls_ssl_get_alpn_protocol(&a->link->ssl)!=NULL;
}
static int worker(void *ctx) {
    Link *l=ctx;
    SDL_AtomicSet(&l->done,start(l)?-1:1);
    return 0;
}
int rd_open(App *a) {
    Link *l=calloc(1,sizeof(Link));
    if(!l)return -1;
    l->fd=-1;l->hosting=a->hosting;
    #ifndef RD_BROADCAST
    if(a->hosting) {
        char *dir=SDL_GetPrefPath("KodKalcor","RemoteDesktop");
        char file[2048];
        if(dir&&snprintf(file,sizeof(file),"%saccess.v1",dir)<(int)sizeof(file)) {
            FILE *f=fopen(file,"rb");
            if(f) {
                l->keys.has_personal=fread(l->keys.personal,1,16,f)==16&&fgetc(f)==EOF;
                fclose(f);
            }
        }
        SDL_free(dir);
    }
#endif
    l->keys.method=a->hosting?RD_TEMPORARY:!*a->pass?RD_REQUEST:a->personal?RD_PERSONAL:RD_TEMPORARY;
    a->registered=0;a->comparison[0]=0;
    memcpy(l->id,a->hosting?a->id:a->target,10);
    memcpy(l->pass,a->pass,sizeof(l->pass));
    mbedtls_entropy_init(&l->entropy);
    mbedtls_ctr_drbg_init(&l->rng);
    mbedtls_ssl_init(&l->ssl);
    mbedtls_ssl_config_init(&l->cfg);
    a->link=l;
    a->state=DIAL;
    a->started=SDL_GetTicks();
    l->worker=SDL_CreateThread(worker,"connection",l);
    return l->worker?0:-1;
}
int rd_send(App *a,int type,const void *data,unsigned len) {
    Link *l=a->link;
    if(!l||l->worker||len>RD_MAX_PAYLOAD)return -1;
    rd_message_header h={htonl(len),htons(type),htons(RD_PROTOCOL_VERSION)};
    unsigned char *packet=malloc(len+8);
    if(!packet)return -1;
    memcpy(packet,&h,8);
    if(len)memcpy(packet+8,data,len);
    unsigned pos=0;
    while(pos<len+8) {
        int n=mbedtls_ssl_write(&l->ssl,packet+pos,len+8-pos);
        if(n==MBEDTLS_ERR_SSL_WANT_WRITE && wait_io(l,POLLOUT,1000)>0)continue;
        if(n<=0)break;
        pos+=n;
    }
    free(packet);
    if(pos!=len+8){a->state=ENDED;return -1;}
    return 0;
}
int rd_poll(App *a) {
    Link *l=a->link;
    if(l->worker) {
        int r=SDL_AtomicGet(&l->done);
        if(r<0)return -1;
        if(r!=1) {
            if(r==2){a->registered=1;strcpy(a->status,"Готово. Передайте ID собеседнику");}
            return SDL_GetTicks()-a->started>300000?-1:0;
        }
        SDL_WaitThread(l->worker,NULL);l->worker=NULL;
        a->method=l->keys.method;
        if(a->method==RD_REQUEST&&rd_pair_code(&l->ssl,a->comparison))return -1;
        a->state=a->hosting?APPROVE:WAIT;
        a->started=a->last=SDL_GetTicks();
        mbedtls_platform_zeroize(a->pass,sizeof(a->pass));
        if(a->hosting && rd_send(a,RD_MSG_HELLO,NULL,0))return -1;
        const char *protocol=mbedtls_ssl_get_alpn_protocol(&l->ssl);
        a->phone_protocol=protocol&&(!strcmp(protocol,RD_PHONE_PROTOCOL)||!strcmp(protocol,RD_MOBILE6));
        a->fast=protocol&&(!strcmp(protocol,RD_MOBILE6)||!strcmp(protocol,RD_PORT6));
        if(!a->hosting&&a->method!=RD_REQUEST&&protocol&&(a->phone_protocol||a->fast||!strcmp(protocol,RD_LOGIN_PROTOCOL))&&
           rd_send(a,RD_MSG_PASSWORD_LOGIN,NULL,0))return -1;
    }
    for(int k=0;k<48;++k) {
        if(l->cap-l->have<16384) {
            if(l->have>RD_MAX_PAYLOAD+8)return -1;
            unsigned cap=l->have+32768;
            void *p=realloc(l->buf,cap);if(!p)return -1;
            l->buf=p;l->cap=cap;
        }
        int n=mbedtls_ssl_read(&l->ssl,l->buf+l->have,16384);
        if(n==MBEDTLS_ERR_SSL_WANT_READ || n==MBEDTLS_ERR_SSL_WANT_WRITE)break;
        if(n<=0)return -1;
        l->have+=n;
        while(l->have>=8) {
            rd_message_header h;
            memcpy(&h,l->buf,8);
            unsigned len=ntohl(h.payload_size);
            if(ntohs(h.version)!=RD_PROTOCOL_VERSION || len>RD_MAX_PAYLOAD)return -1;
            if(l->have<len+8)break;
            a->last=SDL_GetTicks();
            if(rd_receive(a,ntohs(h.type),l->buf+8,len))return -1;
            l->have-=len+8;
            memmove(l->buf,l->buf+len+8,l->have);
        }
    }
    return SDL_GetTicks()-a->last>(a->state==ACTIVE?120000u:65000u)?-1:0;
}
void rd_end(App *a) {
    Link *l=a->link;
    if(!l)return;
    SDL_AtomicSet(&l->stop,1);
    if(l->worker)SDL_WaitThread(l->worker,NULL);
    if(l->fd>=0)close(l->fd);
    mbedtls_ssl_free(&l->ssl);mbedtls_ssl_config_free(&l->cfg);
    mbedtls_ctr_drbg_free(&l->rng);mbedtls_entropy_free(&l->entropy);
    free(l->buf);mbedtls_platform_zeroize(l,sizeof(*l));free(l);a->link=NULL;
}
