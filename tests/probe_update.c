#include "rd_updates.h"
int main(int argc,char **argv){
    if(argc==2)return rd_update_probe(argv[1]);
    if(argc!=4)return 10;
    char data[RD_MANIFEST_MAX+1];
    FILE *f=fopen(argv[1],"rb");
    if(!f)return 11;
    size_t n=fread(data,1,sizeof(data),f);fclose(f);
    rd_release r;
    if(rd_check_release("0.0.0",argv[2],data,n,&r)!=1)return 12;
    f=fopen(argv[3],"rb");if(!f)return 13;
    int ok=rd_package_matches(&r,f);
    fclose(f);
    if(ok)printf("Signed package verified: %s %s\n",r.version,argv[2]);
    return ok?0:14;
}
