#include "rd_direct.h"
#include <ws2tcpip.h>
#include <juice/juice.h>
#include <mbedtls/gcm.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* Direct media only. Control, policy and the reliable copy stay on the TLS stream.
 * At most one outstanding UDP frame prevents interleaved decoder references. */
#define CHUNK 1100u
#define PIECES 120u
#define TAG 16u
#define CAPACITY (CHUNK*PIECES)
#define RETRY_MS 240u

struct rd_direct {
    juice_agent_t *ice;
    mbedtls_gcm_context gcm;
    CRITICAL_SECTION lock;
    volatile LONG gathered;
    ULONGLONG started,sent;
    int sender,local,described,answered,disabled;
    uint32_t seq,total,have,high,confirmed;
    uint8_t seen[PIECES],bytes[CAPACITY],ack[24];
    uint8_t *saved;
    uint32_t saved_size;
};

int rd_network_option(const wchar_t *name){
    wchar_t file[MAX_PATH];
    return !rd_profile_path(file,L"connection.ini")&&GetPrivateProfileIntW(L"connection",name,0,file)==1;
}
void rd_network_options(HWND window,int save){
    const wchar_t *names[]={L"direct",L"reconnect"};
    wchar_t file[MAX_PATH];
    if(rd_profile_path(file,L"connection.ini"))return;
    for(int i=0;i<2;++i){
        if(!save)CheckDlgButton(window,2080+i,rd_network_option(names[i])?BST_CHECKED:BST_UNCHECKED);
        else WritePrivateProfileStringW(L"connection",names[i],IsDlgButtonChecked(window,2080+i)?L"1":L"0",file);
    }
}
static void put32(uint8_t *p,uint32_t n){n=htonl(n);memcpy(p,&n,4);}
static uint32_t get32(const uint8_t *p){uint32_t n;memcpy(&n,p,4);return ntohl(n);}
static void complete(juice_agent_t *a,void *user){
    (void)a;
    rd_direct *d=user;
    InterlockedExchange(&d->gathered,1);
}
static void receive(juice_agent_t *a,const char *bytes,size_t n,void *user){
    (void)a;
    rd_direct *d=user;
    const uint8_t *p=(const uint8_t *)bytes;
    /* No UI or network calls under this lock. The network callback only copies
       bounded fragments. Authentication is done on the owning thread. */
    if(d->sender){
        if(n==24&&!memcmp(p,"RDA1",4)){
            EnterCriticalSection(&d->lock);
            memcpy(d->ack,p,n);
            LeaveCriticalSection(&d->lock);
        }
        return;
    }
    if(n<=16||n>16+CHUNK||memcmp(p,"RDV1",4))return;
    uint32_t seq=get32(p+4),total=get32(p+8),i=get32(p+12);
    if(!seq||total>CAPACITY||total<TAG+RD_FRAME_WIRE_HEADER_SIZE||
       i>=PIECES||i*CHUNK>=total||n-16!=min(CHUNK,total-i*CHUNK))return;
    EnterCriticalSection(&d->lock);
    if(seq!=d->seq){
        memset(d->seen,0,sizeof(d->seen));
        d->seq=seq;d->total=total;d->have=0;
    }
    if(total==d->total&&!d->seen[i]){
        memcpy(d->bytes+i*CHUNK,p+16,n-16);
        d->seen[i]=1;
        d->have+=(uint32_t)n-16;
    }
    LeaveCriticalSection(&d->lock);
}
rd_direct *rd_direct_open(int sender,const uint8_t *key,const char *stun,int test_local){
    rd_direct *d=calloc(1,sizeof(*d));
    if(!d)return NULL;
    d->local=test_local;d->sender=sender;
    InitializeCriticalSection(&d->lock);
    mbedtls_gcm_init(&d->gcm);
    juice_set_log_level(JUICE_LOG_LEVEL_NONE);
    juice_config_t config={0};
    config.concurrency_mode=JUICE_CONCURRENCY_MODE_THREAD;
    config.cb_recv=receive;config.cb_gathering_done=complete;config.user_ptr=d;
    if(stun&&*stun){config.stun_server_host=stun;config.stun_server_port=RD_STUN_PORT;}
    if(test_local)config.bind_address="127.0.0.1";
    d->started=GetTickCount64();
    if(!key||mbedtls_gcm_setkey(&d->gcm,MBEDTLS_CIPHER_ID_AES,key,256)||
       !(d->ice=juice_create(&config))||juice_gather_candidates(d->ice)){
        rd_direct_close(&d);
    }
    return d;
}
void rd_direct_close(rd_direct **link){
    rd_direct *d=*link;
    if(!d)return;
    if(d->ice)juice_destroy(d->ice);
    mbedtls_gcm_free(&d->gcm);
    DeleteCriticalSection(&d->lock);
    if(d->saved)SecureZeroMemory(d->saved,d->saved_size);
    free(d->saved);
    SecureZeroMemory(d,sizeof(*d));free(d);
    *link=NULL;
}
int rd_direct_offer(rd_direct *d,uint8_t *out){
    if(!d||d->described||d->disabled)return 0;
    if(!InterlockedCompareExchange(&d->gathered,0,0)&&GetTickCount64()-d->started<3500)return 0;
    d->described=1;
    out[0]=RD_ICE_SDP;
    if(juice_get_local_description(d->ice,(char *)out+1,RD_DIRECT_SIGNAL-1))return -1;
    return (int)strlen((char *)out+1)+1;
}
static int safe_candidates(const char *sdp,int local){
    const char *line=sdp;
    int count=0;
    while(*line){
        const char *end=strpbrk(line,"\r\n");
        size_t len=end?(size_t)(end-line):strlen(line);
        if(len>=JUICE_MAX_CANDIDATE_SDP_STRING_LEN)return 0;
        if(!strncmp(line,"a=candidate:",12)){
            char addr[64],type[12],mode[6];
            unsigned port=0;
            struct in_addr v4;
            struct in6_addr v6;
            if(++count>20||sscanf(line+12,"%*s 1 %5s %*u %63s %u typ %11s",mode,addr,&port,type)!=4||
               _stricmp(mode,"UDP")||port<1024||port>65535||
               (strcmp(type,"host")&&strcmp(type,"srflx")))return 0;
            if(InetPtonA(AF_INET,addr,&v4)==1){
                unsigned ip=ntohl(v4.s_addr);
                if(local?ip!=0x7f000001u:((ip>>24)==127||!(ip>>24)||(ip>>24)>=224))return 0;
            }else if(local||InetPtonA(AF_INET6,addr,&v6)!=1||IN6_IS_ADDR_LOOPBACK(&v6)||
                     IN6_IS_ADDR_MULTICAST(&v6)||IN6_IS_ADDR_UNSPECIFIED(&v6)||IN6_IS_ADDR_V4MAPPED(&v6))return 0;
        }else if(strncmp(line,"a=ice-ufrag:",12)&&strncmp(line,"a=ice-pwd:",10)&&
                 strncmp(line,"a=end-of-candidates",19)&&strncmp(line,"a=ice-options:",14))return 0;
        if(!end)break;
        line=end+strspn(end,"\r\n");
    }
    return count>0;
}
int rd_direct_answer(rd_direct *d,const uint8_t *data,size_t size){
    if(!d||d->answered||size<2||data[0]!=RD_ICE_SDP||size>=RD_DIRECT_SIGNAL||memchr(data,0,size))return -1;
    char sdp[RD_DIRECT_SIGNAL];
    memcpy(sdp,data+1,size-1);sdp[size-1]=0;
    d->answered=1;
    return safe_candidates(sdp,d->local)?juice_set_remote_description(d->ice,sdp):-1;
}
int rd_direct_ready(rd_direct *d){
    if(!d||!d->described||!d->answered||d->disabled)return 0;
    juice_state_t state=juice_get_state(d->ice);
    return state==JUICE_STATE_COMPLETED||state==JUICE_STATE_CONNECTED;
}

/* AES-GCM uses a fresh TLS-delivered key for every connection. Separate IV
 * domains for frames and ACKs, with a strictly increasing counter in each.
 * An exhausted counter permanently returns this link to TLS. */
int rd_direct_send(rd_direct *d,uint32_t seq,const uint8_t *packet,uint32_t size,ULONGLONG now){
    if(!d||!d->sender||d->saved_size||size>CAPACITY-TAG||size<RD_FRAME_WIRE_HEADER_SIZE||
       !rd_direct_ready(d))return 0;
    if(!seq||seq<=d->high){d->disabled=1;return 0;}
    d->high=seq;
    uint8_t *saved=realloc(d->saved,size);
    if(!saved)return 0;
    d->saved=saved;
    uint8_t header[16+CHUNK]="RDV1";
    put32(header+4,seq);put32(header+8,size+TAG);
    if(mbedtls_gcm_crypt_and_tag(&d->gcm,MBEDTLS_GCM_ENCRYPT,size,header,12,NULL,0,
       packet,d->bytes,TAG,d->bytes+size))return 0;
    for(uint32_t off=0;off<size+TAG;off+=CHUNK){
        unsigned n=min(CHUNK,size+TAG-off);
        put32(header+12,off/CHUNK);
        memcpy(header+16,d->bytes+off,n);
        if(juice_send(d->ice,(const char *)header,n+16)){
            d->disabled=1;return 0;
        }
    }
    memcpy(saved,packet,size);d->saved_size=size;d->sent=now;
    return 1;
}
int rd_direct_pending(rd_direct *d){return d&&d->saved_size;}
int rd_direct_retry(rd_direct *d,ULONGLONG now,const uint8_t **data,uint32_t *size){
    if(!rd_direct_pending(d)||now-d->sent<RETRY_MS)return 0;
    *data=d->saved;*size=d->saved_size;
    d->saved_size=0;d->disabled=1;
    return 1;
}
int rd_direct_read(rd_direct *d,uint32_t seq,uint8_t **data,uint32_t *size){
    if(!d||d->sender||!seq||seq<=d->high)return 0;
    uint8_t *packet=NULL;
    uint32_t n=0;
    EnterCriticalSection(&d->lock);
    if(d->seq==seq&&d->have==d->total){
        n=d->total;
        packet=malloc(n);
        if(packet)memcpy(packet,d->bytes,n);
        d->seq=0;
    }
    LeaveCriticalSection(&d->lock);
    if(!packet)return 0;
    uint8_t iv[12]="RDV1";
    put32(iv+4,seq);put32(iv+8,n);
    uint8_t *plain=malloc(n-TAG);
    rd_frame_wire_info wire;
    int ok=plain&&!mbedtls_gcm_auth_decrypt(&d->gcm,n-TAG,iv,sizeof(iv),NULL,0,packet+n-TAG,TAG,packet,plain)&&
           !rd_frame_wire_unpack(plain,n-TAG,&wire)&&wire.frame_number==seq;
    free(packet);
    if(!ok){free(plain);return 0;}
    d->high=seq;*data=plain;*size=n-TAG;
    return 1;
}
void rd_direct_confirm(rd_direct *d,uint32_t seq){
    if(!d||d->sender||seq!=d->high||seq<=d->confirmed)return;
    d->confirmed=seq;
    uint8_t ack[24]="RDA1",iv[12]="RDA1",dummy=0;
    put32(ack+4,seq);put32(iv+4,seq);
    if(!mbedtls_gcm_crypt_and_tag(&d->gcm,MBEDTLS_GCM_ENCRYPT,0,iv,sizeof(iv),NULL,0,
                                 &dummy,&dummy,TAG,ack+8))
        juice_send(d->ice,(const char *)ack,sizeof(ack));
}
uint32_t rd_direct_get_ack(rd_direct *d){
    if(!rd_direct_pending(d))return 0;
    uint8_t ack[24],iv[12]="RDA1",dummy=0;
    EnterCriticalSection(&d->lock);
    memcpy(ack,d->ack,sizeof(ack));memset(d->ack,0,sizeof(d->ack));
    LeaveCriticalSection(&d->lock);
    if(get32(ack+4)!=d->high)return 0;
    put32(iv+4,d->high);
    return mbedtls_gcm_auth_decrypt(&d->gcm,0,iv,sizeof(iv),NULL,0,ack+8,TAG,&dummy,&dummy)?0:d->high;
}
void rd_direct_acked(rd_direct *d,uint32_t seq){
    if(rd_direct_pending(d)&&seq==d->high){
        SecureZeroMemory(d->saved,d->saved_size);d->saved_size=0;
    }
}
