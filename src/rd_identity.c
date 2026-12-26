#include "rd_identity.h"
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef RD_DEFAULT_RELAY
#define RD_DEFAULT_RELAY ""
#endif

static int random_bytes(void *buf,ULONG size) {
    return BCryptGenRandom(NULL,buf,size,BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0;
}

static int local_path(wchar_t path[MAX_PATH],const wchar_t *file) {
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,MAX_PATH);
    if (!n || n>=MAX_PATH-48)return -1;
    wcscat(path,L"\\RemoteDesktop");
    if (!CreateDirectoryW(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS)return -1;
    wcscat(path,L"\\");
    wcscat(path,file);
    return 0;
}
int rd_id_parse(const char *text,char id[10]) {
    int n=0;
    for (;*text;text++) {
        if(*text==' ' || *text=='-')continue;
        if(*text<'0'||*text>'9'||n==RD_ID_LEN)return -1;
        id[n++]=*text;
    }
    id[n]=0;
    return n==RD_ID_LEN && id[0]!='0'?0:-1;
}

int rd_id_load(char id[10]) {
    wchar_t path[MAX_PATH];
    if(local_path(path,L"device.id"))return -1;
    for(int attempt=0;attempt<8;attempt++) {
        HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        DWORD bytes=0;
        if(f!=INVALID_HANDLE_VALUE) {
            char stored[11]={0};
            int ok=ReadFile(f,stored,10,&bytes,NULL) && bytes==9 && !rd_id_parse(stored,id);
            CloseHandle(f);
            return ok?0:-1;
        }
        DWORD error=GetLastError();
        if(error==ERROR_SHARING_VIOLATION) {Sleep(15);continue;}
        if(error!=ERROR_FILE_NOT_FOUND)return -1;
        uint32_t r=0;
        do { if(random_bytes(&r,sizeof(r)))return -1; } while(r>=3600000000U);
        snprintf(id,10,"%09u",100000000U+r%900000000U);
        f=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if(f==INVALID_HANDLE_VALUE) {
            error=GetLastError();
            if(error==ERROR_FILE_EXISTS||error==ERROR_SHARING_VIOLATION)continue;
            return -1;
        }
        int ok=WriteFile(f,id,9,&bytes,NULL) && bytes==9 && FlushFileBuffers(f);
        CloseHandle(f);
        return ok?0:-1;
    }
    return -1;
}
void rd_id_label(wchar_t label[16],const char *id) {
    if(strlen(id)!=9){wcscpy(label,L"—");return;}
    swprintf(label,16,L"%.3hs %.3hs %.3hs",id,id+3,id+6);
}
void rd_id_room(const char *id,char room[9]) {
    snprintf(room,9,"%08lX",strtoul(id,NULL,10));
}

static const char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
_Static_assert(sizeof(alphabet)==33,"password alphabet must have 32 symbols");

int rd_password_new(char password[20]) {
    unsigned char entropy[RD_PASSWORD_LEN];
    if(random_bytes(entropy,sizeof(entropy)))return -1;
    int pos=0;
    for(int i=0;i<RD_PASSWORD_LEN;i++) {
        if(i && !(i%4)) password[pos++]='-';
        password[pos++]=alphabet[entropy[i]&31u];
    }
    password[pos]=0;
    SecureZeroMemory(entropy,sizeof(entropy));
    return 0;
}
static int normalize_password(const char *text,unsigned char out[RD_PASSWORD_LEN]) {
    int n=0;
    for(;*text;text++) {
        unsigned char c=(unsigned char)*text;
        if(c==' '||c=='-')continue;
        if(c>='a'&&c<='z')c-='a'-'A';
        if(!strchr(alphabet,c)||n==RD_PASSWORD_LEN)return -1;
        out[n++]=c;
    }
    return n==RD_PASSWORD_LEN?0:-1;
}
int rd_password_valid(const char *text) {
    unsigned char normalized[RD_PASSWORD_LEN];
    int ok=!normalize_password(text,normalized);
    SecureZeroMemory(normalized,sizeof(normalized));
    return ok;
}
int rd_password_key(const char *id,const char *password,unsigned char key[16]) {
    unsigned char normalized[RD_PASSWORD_LEN];
    char salt[48],clean[10];
    BCRYPT_ALG_HANDLE h=NULL;
    int rc=-1;
    SecureZeroMemory(key,16);
    if(rd_id_parse(id,clean)||normalize_password(password,normalized))goto done;
    int n=snprintf(salt,sizeof(salt),"RemoteDesktop/ID/v1/%s",clean);
    if(BCryptOpenAlgorithmProvider(&h,BCRYPT_SHA256_ALGORITHM,NULL,BCRYPT_ALG_HANDLE_HMAC_FLAG))goto done;
    if(!BCryptDeriveKeyPBKDF2(h,normalized,sizeof(normalized),(PUCHAR)salt,n,210000,key,16,0))rc=0;
done:
    if(h)BCryptCloseAlgorithmProvider(h,0);
    SecureZeroMemory(normalized,sizeof(normalized));
    return rc;
}

static int parse_endpoint(const char *value,char host[256],uint16_t *port) {
    size_t n=strcspn(value,":");
    if(!n||n>253||strspn(value,"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.-")!=n)
        return -1;
    *port=RD_RELAY_PORT;
    if(value[n] && rd_pair_port(value+n+1,port))return -1;
    memcpy(host,value,n);
    host[n]=0;
    return 0;
}
int rd_network_parse(const char *value,rd_network *network) {
    rd_network result={.port=RD_RELAY_PORT};
    if(*value) {
        char first[264]={0};
        size_t n=strcspn(value,",");
        if(n>=sizeof(first))return -1;
        memcpy(first,value,n);
        if(parse_endpoint(first,result.relay,&result.port))return -1;
        if(value[n]) {
            const char *next=value+n+1;
            next+=strspn(next," ");
            if(parse_endpoint(next,result.second,&result.second_port))return -1;
            if(!_stricmp(result.relay,result.second) && result.port==result.second_port)return -1;
        }
    }
    *network=result;
    return 0;
}
void rd_network_format(const rd_network *net,wchar_t value[544]) {
    wchar_t first[264],second[264]=L"";
    if(net->port==RD_RELAY_PORT)swprintf(first,264,L"%hs",net->relay);
    else swprintf(first,264,L"%hs:%u",net->relay,net->port);
    if(*net->second) {
        if(net->second_port==RD_RELAY_PORT)swprintf(second,264,L", %hs",net->second);
        else swprintf(second,264,L", %hs:%u",net->second,net->second_port);
    }
    swprintf(value,544,L"%ls%ls",first,second);
}

/* The host and viewer prefer opposite ends of the same relay pair. If one
 * node goes down, both can still rendezvous on the surviving node. */
int rd_network_route(const rd_network *net,const char *id,int host,int loopback,rd_transport_config *cfg) {
    if(!*net->relay || strlen(id)!=RD_ID_LEN)return -1;
    if(loopback && (strcmp(net->relay,"127.0.0.1") ||
       (*net->second && strcmp(net->second,"127.0.0.1"))))return -1;
    int reverse=*net->second && (((id[RD_ID_LEN-1]-'0')&1) ^ !host);
    cfg->bind_address=reverse?net->second:net->relay;
    cfg->port=reverse?net->second_port:net->port;
    cfg->alternate_relay=*net->second?(reverse?net->relay:net->second):NULL;
    cfg->alternate_port=reverse?net->port:net->second_port;
    return 0;
}
static int read_relay(const wchar_t *path, char text[544]) {
    wchar_t value[544];
    DWORD n=GetPrivateProfileStringW(L"connection",L"relay",L"",value,544,path);
    if(n>=543||!WideCharToMultiByte(CP_UTF8,0,value,-1,text,544,NULL,NULL))return -1;
    return 0;
}

int rd_network_default(rd_network *network) {
    wchar_t path[MAX_PATH];
    char text[544];
    DWORD len=GetModuleFileNameW(NULL,path,MAX_PATH);
    if(!len || len>=MAX_PATH)return -1;
    wchar_t *base=wcsrchr(path,L'\\');
    if(!base || base-path+ARRAYSIZE(L"\\rd-server.ini")>MAX_PATH)return -1;
    wcscpy(base,L"\\rd-server.ini");
    if(read_relay(path,text))return -1;
    const char *address=*text?text:RD_DEFAULT_RELAY;
    if(!*address)return RD_NETWORK_MISSING;
    return rd_network_parse(address,network);
}

int rd_network_personal(rd_network *network) {
    wchar_t path[MAX_PATH];
    char text[544];
    if(local_path(path,L"network.ini")||read_relay(path,text))return -1;
    if(!*text)return RD_NETWORK_MISSING;
    return rd_network_parse(!strcmp(text,"@lan")?"":text,network);
}
int rd_network_load(rd_network *network) {
    int rc=rd_network_personal(network);
    return rc==RD_NETWORK_MISSING?rd_network_default(network):rc;
}
int rd_network_save(const rd_network *network) {
    wchar_t path[MAX_PATH],value[544]=L"@lan";
    if(local_path(path,L"network.ini"))return -1;
    if(network && *network->relay)rd_network_format(network,value);
    return WritePrivateProfileStringW(L"connection",L"relay",network?value:NULL,path)?0:-1;
}

/* A query names a single device. Replies contain the transaction nonce and
 * the ephemeral TCP port only. Peer authentication is done by TLS. */
enum { QUERY_BYTES=29, REPLY_BYTES=31 };
SOCKET rd_discovery_open(int loopback) {
    SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(s==INVALID_SOCKET)return s;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(RD_DISCOVERY_PORT)};
    local.sin_addr.s_addr=htonl(loopback?INADDR_LOOPBACK:INADDR_ANY);
    int exclusive=1;
    u_long nb=1;
    if(setsockopt(s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(char*)&exclusive,sizeof(exclusive)) ||
       bind(s,(struct sockaddr*)&local,sizeof(local))||ioctlsocket(s,FIONBIO,&nb)) {
        closesocket(s);return INVALID_SOCKET;
    }
    return s;
}
void rd_discovery_tick(SOCKET s,const char *id,uint16_t port) {
    if(s==INVALID_SOCKET || !port)return;
    for(int i=0;i<8;i++) {
        struct sockaddr_in sender={0};
        int len=sizeof(sender);
        unsigned char packet[REPLY_BYTES];
        int n=recvfrom(s,(char*)packet,sizeof(packet),0,(struct sockaddr*)&sender,&len);
        if(n==SOCKET_ERROR)break;
        if(n!=QUERY_BYTES||memcmp(packet,"RDI?",4)||memcmp(packet+4,id,9))continue;
        packet[3]='!';
        packet[29]=(unsigned char)(port>>8);
        packet[30]=(unsigned char)port;
        sendto(s,(char*)packet,sizeof(packet),0,(struct sockaddr*)&sender,len);
    }
}
int rd_discovery_resolve(const char *id,int loopback,char address[16],uint16_t *port) {
    unsigned char query[QUERY_BYTES]="RDI?";
    if(strlen(id)!=RD_ID_LEN||random_bytes(query+13,16))return -1;
    memcpy(query+4,id,9);
    SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(s==INVALID_SOCKET)return -1;
    int yes=1,ok=-1;
    if(!loopback&&setsockopt(s,SOL_SOCKET,SO_BROADCAST,(char*)&yes,sizeof(yes)))goto done;
    struct sockaddr_in dest={.sin_family=AF_INET,.sin_port=htons(RD_DISCOVERY_PORT)};
    dest.sin_addr.s_addr=htonl(loopback?INADDR_LOOPBACK:INADDR_BROADCAST);
    for(int attempt=0;attempt<4;attempt++) {
        if(sendto(s,(char*)query,sizeof(query),0,(struct sockaddr*)&dest,sizeof(dest))!=QUERY_BYTES)break;
        ULONGLONG until=GetTickCount64()+480;
        while(1) {
            ULONGLONG now=GetTickCount64();
            if(now>=until)break;
            fd_set reads;
            FD_ZERO(&reads);
            FD_SET(s,&reads);
            struct timeval timeout={0,(long)(until-now)*1000};
            if(select(0,&reads,NULL,NULL,&timeout)<=0)break;
            struct sockaddr_in src={0};
            unsigned char reply[REPLY_BYTES];
            int len=sizeof(src);
            int n=recvfrom(s,(char*)reply,sizeof(reply),0,(struct sockaddr*)&src,&len);
            if(n!=REPLY_BYTES||src.sin_port!=dest.sin_port||memcmp(reply,"RDI!",4)||
               memcmp(query+4,reply+4,25))continue;
            *port=(uint16_t)((reply[29]<<8)|reply[30]);
            if(*port && inet_ntop(AF_INET,&src.sin_addr,address,16)) {ok=0;goto done;}
        }
    }
done:
    closesocket(s);
    return ok;
}
