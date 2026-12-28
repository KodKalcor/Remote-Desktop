#include "webdav.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <curl/curl.h>
#include <libsecret/secret.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/base64.h>
#include <dlfcn.h>

/* The session can still use WebDAV on desktops without Secret Service. */
int dav_vault(int op,rd_dav *a){
    static const SecretSchema schema={
        .name="dev.kodkalcor.remote.webdav",
        .flags=SECRET_SCHEMA_NONE,
        .attributes={{"profile",SECRET_SCHEMA_ATTRIBUTE_STRING},{NULL,0}}
    };
    static void *handle;
    if(!handle)handle=dlopen("libsecret-1.so.0",RTLD_NOW|RTLD_LOCAL);
    if(!handle)return -1;
    __typeof__(&secret_password_store_sync) save=dlsym(handle,"secret_password_store_sync");
    __typeof__(&secret_password_lookup_sync) read=dlsym(handle,"secret_password_lookup_sync");
    __typeof__(&secret_password_clear_sync) erase=dlsym(handle,"secret_password_clear_sync");
    __typeof__(&secret_password_free) release=dlsym(handle,"secret_password_free");
    if(!save||!read||!erase||!release)return -1;
    if(op==VAULT_DELETE)return erase(&schema,NULL,NULL,"profile","primary",NULL)?0:-1;
    size_t n=0;
    if(op==VAULT_SAVE){
        unsigned char encoded[2048];
        if(mbedtls_base64_encode(encoded,sizeof(encoded),&n,(unsigned char *)a,sizeof(*a)))return -1;
        int ok=save(&schema,SECRET_COLLECTION_DEFAULT,"Remote Desktop WebDAV",
                   (const char *)encoded,NULL,NULL,"profile","primary",NULL);
        mbedtls_platform_zeroize(encoded,sizeof(encoded));
        return ok?0:-1;
    }
    char *value=read(&schema,NULL,NULL,"profile","primary",NULL);
    if(!value)return -1;
    int bad=mbedtls_base64_decode((unsigned char *)a,sizeof(*a),&n,(unsigned char *)value,strlen(value));
    release(value);
    return !bad&&n==sizeof(*a)?0:-1;
}
typedef struct { char *bytes,*etag; size_t length; } Response;
static size_t read_body(char *ptr,size_t size,size_t count,void *arg){
    Response *response=arg;
    size_t n=size*count;
    if(n>RD_DAV_LIMIT-response->length){response->length=RD_DAV_LIMIT+1;return 0;}
    memcpy(response->bytes+response->length,ptr,n);
    response->length+=n;
    return n;
}
static size_t read_header(char *ptr,size_t size,size_t count,void *arg){
    Response *r=arg;
    size_t n=size*count;
    if(n>=5&&!strncasecmp(ptr,"HTTP/",5))r->etag[0]=0;
    if(n>=5&&!strncasecmp(ptr,"ETag:",5)){
        size_t start=5,end=n;
        while(start<end&&(ptr[start]==' '||ptr[start]=='\t'))start++;
        while(end>start&&strchr("\r\n \t",ptr[end-1]))end--;
        if(end-start<192&&!memchr(ptr+start,0,end-start)){
            memcpy(r->etag,ptr+start,end-start);
            r->etag[end-start]=0;
        }
    }
    return n;
}
int dav_exchange(void *ctx,const rd_dav *a,const char *url,const char *upload,size_t length,
                 char *bytes,size_t *received,char etag[192]){
    (void)ctx;
    CURL *curl=curl_easy_init();
    if(!curl)return 0;
    Response r={bytes,etag,0};
    struct curl_slist *headers=NULL;
    long status=0;
    char conditional[220];
#define SET(key,val) do{if(curl_easy_setopt(curl,CURLOPT_##key,val)!=CURLE_OK)goto done;}while(0)
#ifdef RD_TEST_CA
    SET(CAINFO,getenv("RD_TEST_CA_FILE"));
#endif
    SET(URL,url); SET(PROTOCOLS_STR,"https");
    SET(FOLLOWLOCATION,0L);SET(CONNECTTIMEOUT,10L);SET(TIMEOUT,30L);SET(NOSIGNAL,1L);
    SET(USERNAME,a->user);SET(PASSWORD,a->secret);SET(HTTPAUTH,(long)CURLAUTH_BASIC);
    SET(WRITEFUNCTION,read_body);SET(WRITEDATA,&r);
    SET(HEADERFUNCTION,read_header);SET(HEADERDATA,&r);
    if(upload){
        snprintf(conditional,sizeof(conditional),"%s: %s",etag[0]=='*'?"If-None-Match":"If-Match",etag);
        headers=curl_slist_append(NULL,conditional);
        if(!headers)goto done;
        struct curl_slist *all=curl_slist_append(headers,"Content-Type: application/json");
        if(!all)goto done;
        SET(HTTPHEADER,all);SET(CUSTOMREQUEST,"PUT");
        SET(POSTFIELDSIZE,(long)length);SET(POSTFIELDS,upload);
    }
    if(!curl_easy_perform(curl))curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
#undef SET
done:
    *received=r.length;
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return (int)status;
}
