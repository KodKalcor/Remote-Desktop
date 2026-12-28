#include "webdav.h"
#include <stdio.h>
#include <string.h>
#define CHECK(v) do{if(!(v)){fprintf(stderr,"%s failed at %d\n",#v,__LINE__);return 1;}}while(0)
int main(int argc,char **argv){
    static rd_catalog local,remote;
    rd_dav a={"","test","demo:password",0};
    CHECK(argc==2&&strlen(argv[1])<sizeof(a.folder)-20);
    strcpy(a.folder,argv[1]);
    CHECK(rd_catalog_edit(&local,"912345678","Первый","Офис",1,0)==1);
    CHECK(rd_sync_run(&a,&local,dav_exchange,NULL)==RD_SYNC_OK);
    CHECK(rd_sync_run(&a,&remote,dav_exchange,NULL)==RD_SYNC_OK&&remote.count==1);
    CHECK(rd_catalog_edit(&remote,"912345678","Второй","Дом",0,0)==1);
    CHECK(rd_sync_run(&a,&remote,dav_exchange,NULL)==RD_SYNC_OK);
    CHECK(rd_sync_run(&a,&local,dav_exchange,NULL)==RD_SYNC_OK&&!strcmp(local.contacts[0].name,"Второй"));
    strcat(a.folder,"/redirect");
    CHECK(rd_sync_run(&a,&local,dav_exchange,NULL)==RD_SYNC_RESOURCE);
    strcpy(a.folder,argv[1]);strcat(a.folder,"/too-large");
    CHECK(rd_sync_run(&a,&local,dav_exchange,NULL)==RD_SYNC_LIMIT);
    puts("Verified HTTPS WebDAV exchange, conflict, redirects and response limits.");
    return 0;
}
