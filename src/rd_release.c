/* Shared by the Windows and SDL clients. The signed channel contains only
 * package names and digests. A manifest can never specify an arbitrary URL. */
#include "rd_release.h"
#include "rd_release_key.h"
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <stdlib.h>
#include <string.h>

int rd_update_due(int mode,int manual,int idle,uint64_t now,uint64_t next){
    return idle&&(manual||((mode==RD_UPDATE_ASK||mode==RD_UPDATE_AUTO)&&now>=next));
}
static int decimal(const char **at,unsigned max,unsigned *out) {
    const char *s=*at;
    if(*s<'0'||*s>'9'||(*s=='0'&&s[1]>='0'&&s[1]<='9'))return -1;
    unsigned value=0;
    do{
        unsigned digit=(unsigned)(*s++-'0');
        if(value>(max-digit)/10)return -1;
        value=value*10+digit;
    }while(*s>='0'&&*s<='9');
    *out=value;*at=s;return 0;
}
int rd_version_number(const char *s,uint64_t *number) {
    uint64_t v=0;
    if(!s||!number)return -1;
    for(int k=0;k<3;k++){
        unsigned part;
        if(decimal(&s,9999,&part)||*s!=(k==2?'\0':'.'))return -1;
        s++;
        v=v*10000+part;
    }
    *number=v;return 0;
}
static int hex(unsigned char *dst,size_t cap,const char *s,size_t chars) {
    if((chars&1)||chars>cap*2)return -1;
    unsigned v=0;
    for(size_t i=0;i<chars;i++){
        char c=s[i];
        if(c>='0'&&c<='9')v=(v<<4)|(unsigned)(c-'0');
        else if(c>='a'&&c<='f')v=(v<<4)|(unsigned)(c-'a'+10);
        else return -1;
        if(i&1){*dst++=(unsigned char)v;v=0;}
    }
    return 0;
}
static int verify(const char *text,size_t n,const char *s,size_t chars) {
    unsigned char pub[(sizeof(RD_RELEASE_KEY_HEX)-1)/2],sig[80],hash[32];
    if(!chars||hex(sig,sizeof(sig),s,chars)||hex(pub,sizeof(pub),RD_RELEASE_KEY_HEX,sizeof(pub)*2)||
       mbedtls_sha256((const unsigned char*)text,n,hash,0))return -1;
    mbedtls_pk_context pk;mbedtls_pk_init(&pk);
    int rc=mbedtls_pk_parse_public_key(&pk,pub,sizeof(pub));
    if(!rc)rc=mbedtls_pk_verify(&pk,MBEDTLS_MD_SHA256,hash,sizeof(hash),sig,chars/2);
    mbedtls_pk_free(&pk);return rc;
}
int rd_check_release(const char *current,const char *target,const void *data,size_t bytes,rd_release *out) {
    if(!out)return -1;
    memset(out,0,sizeof(*out));
    uint64_t local,remote;
    if(!data||!target||!*target||!bytes||bytes>RD_MANIFEST_MAX||memchr(data,0,bytes)||
       rd_version_number(current,&local))return -1;
    char text[RD_MANIFEST_MAX+1];
    memcpy(text,data,bytes);text[bytes]=0;
    if(strncmp(text,"RDUP1 ",6)||text[bytes-1]!='\n')return -1;
    char *sig=strstr(text,"\nsig ");
    if(!sig||verify(text,(size_t)(sig+1-text),sig+5,strlen(sig+5)-1))return -1;
    sig[1]=0;
    char *end=strchr(text,'\n');
    if(!end||end<text+7||end-(text+6)>=(ptrdiff_t)sizeof(out->version))return -1;
    *end++=0;
    if(rd_version_number(text+6,&remote))return -1;
    rd_release release={0};strcpy(release.version,text+6);
    int found=0;
    while(*end){
        char *row=end;end=strchr(row,'\n');
        if(!end)return -1;
        *end++=0;
        char *path=strchr(row,' ');
        if(!path||path==row)return -1;
        *path++=0;
        if(strspn(row,"abcdefghijklmnopqrstuvwxyz0123456789-_.")!=strlen(row)||strstr(row,".."))return -1;
        const char *p=path;
        unsigned n;
        unsigned char digest[32];
        if(decimal(&p,RD_PACKAGE_LIMIT,&n)||!n||*p++!=' '||strlen(p)!=64||hex(digest,32,p,64))return -1;
        if(strcmp(row,target))continue;
        if(found++)return -1;
        release.size=n;memcpy(release.sha256,digest,32);
        int len=snprintf(release.url,sizeof(release.url),RD_DOWNLOAD "/v%s/Remote-Desktop-%s-%s",release.version,release.version,row);
        if(len<=0||(size_t)len>=sizeof(release.url))return -1;
    }
    if(!found)return -1;
    if(remote<=local)return 0;
    *out=release;
    return 1;
}
int rd_package_matches(const rd_release *release,FILE *file){
    if(!release||!file||!release->size||release->size>RD_PACKAGE_LIMIT||fseek(file,0,SEEK_SET))return 0;
    unsigned char buf[32768],hash[32];
    uint32_t n=0;
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    int ok=!mbedtls_sha256_starts(&ctx,0);
    while(ok&&n<release->size){
        size_t used=fread(buf,1,sizeof(buf),file);
        if(!used||used>release->size-n){ok=0;break;}
        n+=(uint32_t)used;
        ok=!mbedtls_sha256_update(&ctx,buf,used);
    }
    ok=ok&&fgetc(file)==EOF&&!ferror(file)&&!mbedtls_sha256_finish(&ctx,hash)&&!memcmp(release->sha256,hash,32);
    mbedtls_sha256_free(&ctx);
    return ok;
}
