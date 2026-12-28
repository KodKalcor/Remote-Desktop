#include "rd_catalog.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(v) do{if(!(v)){fprintf(stderr,"%s failed at %d\n",#v,__LINE__);return 1;}}while(0)
typedef struct {char *data;size_t n;int writes,conflict,noetag,bad;} server;
static int exchange(void *ctx,const rd_dav *a,const char *url,const char *upload,size_t length,
                    char *response,size_t *received,char etag[192]){
    server *s=ctx;
    if(strcmp(url,"https://cloud.example.org:8443/remote.php/dav/files/demo/" RD_DAV_FILE))abort();
    if(strcmp(a->secret,"app password"))return 401;
    if(s->bad)return 301;
    if(!upload){
        if(!s->data)return 404;
        memcpy(response,s->data,s->n);*received=s->n;
        if(!s->noetag)strcpy(etag,"\"v1\"");
        return 200;
    }
    if(!s->data?strcmp(etag,"*"):strcmp(etag,"\"v1\""))abort();
    if(s->conflict){
        if(s->conflict>0)s->conflict--;
        return 412;
    }
    free(s->data);
    s->data=malloc(length+1);memcpy(s->data,upload,length);s->data[length]=0;s->n=length;s->writes++;
    return s->writes==1?201:204;
}
int main(void){
    static rd_catalog a,b,c;
    server s={0};
    rd_dav dav={"https://cloud.example.org:8443/remote.php/dav/files/demo","login","app password",0};
    CHECK(rd_dav_valid(&dav));
    CHECK(!rd_dav_etag("W/\"weak\"")&&!rd_dav_etag("\"\n\"")&&rd_dav_etag("\"version\""));
    const char *bad[]={"http://plaintext.invalid","https://user:pass@host/","https:///","https://a:0/",
        "https://a:65536","https://b/?auth","https://a/abc%","https://a/\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){
        rd_dav test=dav;strcpy(test.folder,bad[i]);CHECK(!rd_dav_valid(&test));
    }
    CHECK(rd_catalog_edit(&a,"111222333","Рабочий","Офис",1,0)==1);
    CHECK(rd_catalog_edit(&a,"111222334","Mac","Дом",0,0)==1);
    CHECK(rd_catalog_edit(&a,"111222334","test\tname","",1,0)==-1);
    uint64_t now=rd_catalog_time();
    rd_visit v={"111222333",now-10000,150,3};
    CHECK(rd_catalog_visit(&a,&v)==1&&rd_catalog_visit(&a,&v)==0);
    CHECK(rd_sync_run(&dav,&a,exchange,&s)==0&&s.writes==1);
    CHECK(!strstr(s.data,dav.user)&&!strstr(s.data,dav.secret)&&!strstr(s.data,"token"));
    CHECK(!rd_sync_run(&dav,&b,exchange,&s)&&b.count==2&&b.used==1&&s.writes==1);
    CHECK(!strcmp(rd_catalog_find(&b,"111222333")->group,"Офис"));
    CHECK(rd_catalog_edit(&a,"111222333","Новый","Группа 2",1,0)==1);
    CHECK(rd_catalog_edit(&b,"555666777","Телефон","Дом",0,0)==1);
    CHECK(!rd_sync_run(&dav,&a,exchange,&s));
    s.conflict=1;CHECK(!rd_sync_run(&dav,&b,exchange,&s)&&s.writes==3&&b.count==3);
    CHECK(!strcmp(rd_catalog_find(&b,"111222333")->name,"Новый"));
    CHECK(rd_catalog_edit(&b,"111222333","","",0,1)==1);
    rd_catalog_clear(&b);CHECK(!b.used);
    CHECK(!rd_sync_run(&dav,&b,exchange,&s)&&!rd_sync_run(&dav,&a,exchange,&s));
    CHECK(rd_catalog_find(&a,"111222333")->deleted&&!a.used);
    CHECK(rd_catalog_edit(&a,"222222222","Другой","",1,0)==1);
    c=a;s.conflict=-1;
    CHECK(rd_sync_run(&dav,&a,exchange,&s)==RD_SYNC_CHANGED&&!memcmp(&c,&a,sizeof(a)));
    s.conflict=0;s.noetag=1;
    CHECK(rd_sync_run(&dav,&a,exchange,&s)==RD_SYNC_UNSAFE);
    s.bad=1;CHECK(rd_sync_run(&dav,&a,exchange,&s)==RD_SYNC_RESOURCE);
    s.bad=0;s.data[0]='!';CHECK(rd_sync_run(&dav,&a,exchange,&s)==RD_SYNC_INVALID&&!memcmp(&c,&a,sizeof(a)));
    strcpy(dav.secret,"wrong");CHECK(rd_sync_run(&dav,&a,exchange,&s)==RD_SYNC_AUTH);
    for(int i=0;i<310;i++){
        v.when=now+100+i;
        CHECK(rd_catalog_visit(&a,&v)==1);
    }
    CHECK(a.used==RD_HISTORY_LIMIT&&a.history[0].when==now+409);
    free(s.data);
    puts("WebDAV create, conditional writes, retries, Unicode groups, history, tombstones and error paths passed.");
    return 0;
}
