#ifndef RD_PAIR_H
#define RD_PAIR_H
#include "rd_password.h"
#include <mbedtls/ssl.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <stdio.h>
#include <string.h>

/* Request-only connections have no shared secret. The owner must compare
 * the TLS channel code out of band and explicitly accept every request. */
enum { RD_TEMPORARY, RD_REQUEST, RD_PERSONAL };
typedef struct {
    unsigned char temporary[16],personal[16];
    int allow_request,has_personal,method;
} rd_pair;
static const char *const rd_modes[]={"RemoteDesktop-v2","RD-request-v1","RD-personal-v1"};

/* Pick one identity before opening TLS. Do not retry with another password
 * type on failure: it would count as an extra sign-in attempt. */
static inline int rd_password_method(const char *s,int force_personal) {
    if(!force_personal&&!rd_normalize_temporary(s,NULL))return RD_TEMPORARY;
    return rd_personal_valid(s)?RD_PERSONAL:-1;
}
static inline int rd_personal_key(const char *id,const char *pass,unsigned char key[16]) {
    char salt[64];
    if(!rd_personal_valid(pass)||strlen(id)!=9||strspn(id,"0123456789")!=9)return -1;
    int n=snprintf(salt,sizeof(salt),"RemoteDesktop/personal/v1/%s",id);
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,(const unsigned char*)pass,strlen(pass),
        (const unsigned char*)salt,n,600000,16,key);
}
static inline int rd_select_key(void *ctx,mbedtls_ssl_context *ssl,const unsigned char *id,size_t size) {
    rd_pair *keys=ctx;
    for(int m=0;m<=RD_PERSONAL;m++) {
        if(strlen(rd_modes[m])!=size || memcmp(id,rd_modes[m],size))continue;
        if((m==RD_REQUEST&&!keys->allow_request)||(m==RD_PERSONAL&&!keys->has_personal))return -1;
        keys->method=m;
        const unsigned char *key=m==RD_REQUEST?(const unsigned char*)rd_modes[m]:
            m==RD_PERSONAL?keys->personal:keys->temporary;
        return mbedtls_ssl_set_hs_psk(ssl,key,m==RD_REQUEST?size:16);
    }
    return -1;
}
static inline int rd_pair_client(mbedtls_ssl_config *config,int mode,const unsigned char *key) {
    if(mode<0||mode>RD_PERSONAL)return -1;
    const unsigned char *id=(const unsigned char*)rd_modes[mode];
    size_t n=strlen(rd_modes[mode]);
    return mbedtls_ssl_conf_psk(config,mode==RD_REQUEST?id:key,mode==RD_REQUEST?n:16,id,n);
}
static inline int rd_pair_code(mbedtls_ssl_context *ssl,char code[10]) {
    static const char label[]="EXPORTER-RemoteDesktop-confirm-v1";
    unsigned char value[4];
    if(mbedtls_ssl_export_keying_material(ssl,value,sizeof(value),label,sizeof(label)-1,NULL,0,0))return -1;
    unsigned n=0;
    for(int i=0;i<4;i++)n=n*256u+value[i];
    snprintf(code,10,"%04u %04u",(n/10000)%10000,n%10000);
    return 0;
}
#endif
