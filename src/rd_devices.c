#include "rd_devices.h"
#include "rd_local.h"
#include <bcrypt.h>
#include <mbedtls/sha256.h>
#include <wchar.h>
#include <string.h>

#define DEVICE_KEY L"viewer.key"
#define TRUST L"devices.dat"

static int valid_settings(const rd_trust *s){
    if(s->version!=1||s->advertise>1||s->listed_only>1||s->count>RD_DEVICE_LIMIT||
       (s->listed_only&&!s->count))return 0;
    unsigned allowed=0;
    for(unsigned i=0;i<s->count;i++){
        const rd_device *d=s->devices+i;
        if(!d->name[0]||!wmemchr(d->name,0,ARRAYSIZE(d->name))||wcspbrk(d->name,L"\r\n\t")||
           d->mask>RD_DEVICE_RIGHTS||(d->mask&&!(d->mask&1))||((d->mask&4)&&!(d->mask&2)))return 0;
        if(d->mask)allowed++;
        for(unsigned j=0;j<i;j++)if(!memcmp(d->key,s->devices[j].key,64))return 0;
    }
    return !s->listed_only||allowed>0;
}
int rd_trust_read(rd_trust *s){
    int rc=rd_secret_load(TRUST,s,sizeof(*s));
    if(rc==1){memset(s,0,sizeof(*s));s->version=1;return 0;}
    return !rc&&valid_settings(s)?0:-1;
}
int rd_trust_write(const rd_trust *s){
    return valid_settings(s)?rd_secret_save(TRUST,s,sizeof(*s)):-1;
}
int rd_trust_lookup(rd_device *peer){
    rd_trust s;
    if(rd_trust_read(&s))return -1;
    peer->name[0]=0;
    peer->mask=RD_DEVICE_RIGHTS;
    static const unsigned char empty[64]={0};
    if(memcmp(peer->key,empty,64)){
        for(unsigned i=0;i<s.count;i++){
            if(!memcmp(peer->key,s.devices[i].key,64)){*peer=s.devices[i];return peer->mask?1:-2;}
        }
    }
    return s.listed_only?-1:0;
}
static int identity(BCRYPT_ALG_HANDLE alg,BCRYPT_KEY_HANDLE *key){
    HANDLE mutex=CreateMutexW(NULL,FALSE,L"Local\\KodKalcor.RemoteDesktop.DeviceIdentity");
    if(!mutex)return -1;
    DWORD locked=WaitForSingleObject(mutex,2500);
    if(locked!=WAIT_OBJECT_0&&locked!=WAIT_ABANDONED){CloseHandle(mutex);return -1;}
    BYTE blob[sizeof(BCRYPT_ECCKEY_BLOB)+96]={0};
    DWORD n=0;
    int rc=rd_secret_load(DEVICE_KEY,blob,sizeof(blob));
    if(rc==1){
        if(BCryptGenerateKeyPair(alg,key,256,0)<0||BCryptFinalizeKeyPair(*key,0)<0||
           BCryptExportKey(*key,NULL,BCRYPT_ECCPRIVATE_BLOB,blob,sizeof(blob),&n,0)<0||
           n!=sizeof(blob)||rd_secret_save(DEVICE_KEY,blob,n))rc=-1;
        else rc=0;
    }else if(!rc){
        if(BCryptImportKeyPair(alg,NULL,BCRYPT_ECCPRIVATE_BLOB,key,blob,sizeof(blob),0)<0)rc=-1;
    }
    SecureZeroMemory(blob,sizeof(blob));ReleaseMutex(mutex);CloseHandle(mutex);
    return rc;
}
/* The proof is bound to this TLS session and the viewer role. A matching
 * device can only narrow an authenticated session's permissions. */
int rd_device_proof(const unsigned char channel[32],unsigned char frame[RD_PROOF_BYTES]){
    BCRYPT_ALG_HANDLE alg=NULL;BCRYPT_KEY_HANDLE key=NULL;
    int rc=-1;
    BYTE blob[sizeof(BCRYPT_ECCKEY_BLOB)+64];
    DWORD n=0;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_ECDSA_P256_ALGORITHM,NULL,0)<0||identity(alg,&key))goto done;
    if(BCryptExportKey(key,NULL,BCRYPT_ECCPUBLIC_BLOB,blob,sizeof(blob),&n,0)<0||n!=sizeof(blob))goto done;
    frame[0]=1;memcpy(frame+1,blob+sizeof(BCRYPT_ECCKEY_BLOB),64);
    if(BCryptSignHash(key,NULL,(BYTE *)channel,32,frame+65,64,&n,0)>=0&&n==64)rc=0;
done:
    if(key)BCryptDestroyKey(key);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    return rc;
}
int rd_check_device(const unsigned char channel[32],const unsigned char *p,size_t n,rd_device *peer){
    memset(peer,0,sizeof(*peer));
    if(n==1&&!p[0])return rd_trust_lookup(peer);
    if(n!=RD_PROOF_BYTES||p[0]!=1)return -1;
    BCRYPT_ALG_HANDLE alg=NULL;BCRYPT_KEY_HANDLE key=NULL;
    BCRYPT_ECCKEY_BLOB header={BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32};
    BYTE blob[sizeof(header)+64];
    memcpy(blob,&header,sizeof(header));memcpy(blob+sizeof(header),p+1,64);
    int rc=-1;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_ECDSA_P256_ALGORITHM,NULL,0)<0||
       BCryptImportKeyPair(alg,NULL,BCRYPT_ECCPUBLIC_BLOB,&key,blob,sizeof(blob),0)<0||
       BCryptVerifySignature(key,NULL,(BYTE *)channel,32,(BYTE *)p+65,64,0)<0)goto done;
    memcpy(peer->key,p+1,64);
    rc=rd_trust_lookup(peer);
done:
    if(key)BCryptDestroyKey(key);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    return rc;
}
void rd_key_label(const unsigned char key[64],wchar_t text[48]){
    unsigned char hash[32];
    *text=0;
    if(mbedtls_sha256(key,64,hash,0))return;
    for(int i=0;i<8;i++)swprintf(text+i*5,6,L"%02X%02X%ls",hash[2*i],hash[2*i+1],i==7?L"":L" ");
}
int rd_device_self(wchar_t text[48]){
    BCRYPT_ALG_HANDLE alg=NULL;BCRYPT_KEY_HANDLE key=NULL;
    BYTE blob[sizeof(BCRYPT_ECCKEY_BLOB)+64];
    DWORD n=0;int rc=-1;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_ECDSA_P256_ALGORITHM,NULL,0)<0||identity(alg,&key))goto done;
    if(BCryptExportKey(key,NULL,BCRYPT_ECCPUBLIC_BLOB,blob,sizeof(blob),&n,0)<0||n!=sizeof(blob))goto done;
    rd_key_label(blob+sizeof(BCRYPT_ECCKEY_BLOB),text);rc=0;
done:
    if(key)BCryptDestroyKey(key);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    return rc;
}
int rd_device_send(rd_connection *c){
    if(!rd_device_peer(c))return 0;
    rd_trust settings;
    unsigned char frame[RD_PROOF_BYTES]={0},channel[32];
    if(rd_trust_read(&settings))return -1;
    if(settings.advertise){
        if(rd_device_channel(c,channel))return -1;
        int rc=rd_device_proof(channel,frame);
        SecureZeroMemory(channel,sizeof(channel));
        if(rc)return -1;
    }
    return rd_connection_send(c,RD_MSG_DEVICE,frame,settings.advertise?sizeof(frame):1);
}
int rd_device_receive(rd_connection *c,const void *data,size_t n,rd_device *peer){
    unsigned char channel[32];
    if(rd_device_channel(c,channel))return -1;
    int rc=rd_check_device(channel,data,n,peer);
    SecureZeroMemory(channel,sizeof(channel));
    return rc;
}
