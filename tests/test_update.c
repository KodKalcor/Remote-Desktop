#include "rd_release.h"
#include "rd_release_key.h"
#include <string.h>
#define CHECK(v) do { if(!(v)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#v);return 1;} } while(0)
static int verify(const rd_release *r,const char *s){
    FILE *f=tmpfile();
    if(!f)return -1;
    int ok=fwrite(s,1,strlen(s),f)==strlen(s)&&rd_package_matches(r,f);
    fclose(f);return ok;
}
int main(void) {
    CHECK(rd_update_due(RD_UPDATE_AUTO,0,1,100,100));
    CHECK(!rd_update_due(RD_UPDATE_NEVER,0,1,100,0));
    CHECK(rd_update_due(RD_UPDATE_NEVER,1,1,1,100));
    CHECK(!rd_update_due(RD_UPDATE_AUTO,1,0,100,1));
    CHECK(!rd_update_due(RD_UPDATE_ASK,0,1,5,100));
    uint64_t n;
    const char *invalid[]={"","1","1.2","1.1.0-beta","00.0.0","1.2.-1","99999.0.1","1.0.0.1","1.0.0\n","0.1.00"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++)CHECK(rd_version_number(invalid[i],&n));
    char channel[]=TEST_CHANNEL;
    size_t size=sizeof(channel)-1;
    rd_release release;
    CHECK(rd_check_release("0.9.9","win64.zip",channel,size,&release)==1);
    CHECK(!strcmp(release.url,RD_DOWNLOAD "/v0.10.3/Remote-Desktop-0.10.3-win64.zip"));
    CHECK(verify(&release,"sealed demo package")==1);
    CHECK(verify(&release,"sealed demo packageX")==0);
    CHECK(verify(&release,"sealed demo packag")==0);
    CHECK(verify(&release,"sealed demo packagX")==0);
    CHECK(!rd_check_release("0.10.3","win64.zip",channel,size,&release));
    CHECK(!rd_check_release("1.0.0","win64.zip",channel,size,&release));
    CHECK(rd_check_release("0.9.1","win64.msi",channel,size,&release)==-1);
    for(size_t i=0;i<size;i++){
        CHECK(rd_check_release("0.9.9","win64.zip",channel,i,&release)==-1);
        channel[i]^=1;
        CHECK(rd_check_release("0.9.9","win64.zip",channel,size,&release)==-1);
        channel[i]^=1;
    }
    puts("Version policy, signed release, tamper rejection and package checks passed");
    return 0;
}
