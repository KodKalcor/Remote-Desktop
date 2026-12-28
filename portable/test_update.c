/* This test runs from a disposable copy made by test_update.py. It exchanges
 * only the copy of the test with a verified release and never launches it. */
#define SDL_MAIN_HANDLED
#define RD_TEST_UPDATE 1
#define RD_VERSION "0.0.0"
static int test_fetch(const char *,const char *,unsigned);
#include "update.c"
#define CHECK(v) do { if(!(v)){fprintf(stderr,"update test failed at %d: %s (%s)\n",__LINE__,#v,update_status());return 1;} } while(0)

static const char *channel;
static rd_release known;
static int checks,packages;
static int test_fetch(const char *url,const char *to,unsigned limit){
    const char *path=NULL;
    if(!strcmp(url,RD_CHANNEL)&&limit==RD_MANIFEST_MAX){checks++;path=channel;}
    else if(!strcmp(url,known.url)&&limit==known.size){packages++;path="verified.archive";}
    else return -1;
    FILE *f=fopen(path,"rb");
    if(!f)return -1;
    FILE *dest=fopen(to,"wb");
    if(!dest){fclose(f);return -1;}
    char buf[16384];size_t n;
    int ok=1;
    while((n=fread(buf,1,sizeof(buf),f))!=0){
        if(n>limit||fwrite(buf,1,n,dest)!=n){ok=0;break;}
        limit-=(unsigned)n;
    }
    if(ferror(f))ok=0;
    fclose(f);if(fclose(dest))ok=0;
    return ok?0:-1;
}
static int finished(void){
    for(int i=0;i<1000&&SDL_AtomicGet(&completed)==0;i++)SDL_Delay(5);
    return SDL_AtomicGet(&completed)!=0;
}
static int disposable(void){
    char cwd[PATH_MAX],actual[PATH_MAX],expected[PATH_MAX];
    if(!getcwd(cwd,sizeof(cwd))||!strstr(cwd,"/rd-upgrade-")||access("isolated-test",F_OK))return 0;
#ifdef __APPLE__
    char path[PATH_MAX];uint32_t cap=sizeof(path);
    if(_NSGetExecutablePath(path,&cap)||!realpath(path,actual)||
       !realpath("RemoteDesktop.app/Contents/MacOS/RemoteDesktop",expected))return 0;
#else
    if(!realpath("/proc/self/exe",actual)||!realpath("RemoteDesktop",expected))return 0;
#endif
    size_t n=strlen(cwd);
    return !strcmp(actual,expected)&&!strncmp(actual,cwd,n)&&actual[n]=='/';
}
int main(int argc,char **argv){
    CHECK(argc==2&&disposable());
    SDL_SetMainReady();CHECK(!SDL_Init(SDL_INIT_TIMER));
    channel=argv[1];
    FILE *f=fopen(channel,"rb");CHECK(f);
    char text[RD_MANIFEST_MAX+1];size_t n=fread(text,1,sizeof(text),f);fclose(f);
    CHECK(rd_check_release(RD_VERSION,SUFFIX,text,n,&known)==1);
    /* The test target uses a real signed public archive. Only subsequent
     * transfers use fixture copies so all modes test identical bytes. */
    int result=-1;
    for(int i=0;i<3&&result;i++)result=fetch(known.url,"verified.archive",known.size);
    CHECK(!result);
    f=fopen("verified.archive","rb");CHECK(f&&rd_package_matches(&known,f));fclose(f);
    load_update("./");
    CHECK(update_mode()==RD_UPDATE_AUTO);
    CHECK(!update_notice());
    f=fopen(up.receipt,"wb");CHECK(f&&fputs("0.0.1",f)>=0&&!fclose(f));
    load_update("./");update_poll(1);
    CHECK(!update_notice()&&access(up.receipt,F_OK));
    f=fopen(up.receipt,"wb");CHECK(f&&fputs(RD_VERSION,f)>=0&&!fclose(f));
    load_update("./");update_poll(0);
    CHECK(!update_notice()&&!access(up.receipt,F_OK));
    update_poll(1);
    CHECK(update_notice()&&strstr(update_notice(),RD_VERSION)&&access(up.receipt,F_OK));
    load_update("./");update_poll(1);CHECK(!update_notice());
    update_set(RD_UPDATE_NEVER);up.next=0;
    update_poll(1);CHECK(!up.worker&&!checks&&!packages);
    update_now();CHECK(finished());update_poll(1);
    CHECK(checks==1&&!packages&&update_pending());
    update_decide(0);CHECK(!up.phase&&!packages);
    update_set(RD_UPDATE_ASK);update_poll(1);CHECK(finished());update_poll(1);
    CHECK(checks==2&&!packages&&update_pending());
    update_decide(1);CHECK(finished());update_poll(0);
    CHECK(packages==1&&up.phase==DOWNLOAD&&access(up.receipt,F_OK));
    update_set(RD_UPDATE_NEVER);update_poll(1);
    CHECK(!up.phase&&!up.worker&&access(up.cache,F_OK)&&access(up.receipt,F_OK));
    update_set(RD_UPDATE_AUTO);update_poll(1);CHECK(finished());update_poll(1);
    CHECK(finished()&&up.phase==DOWNLOAD&&packages==2);
    f=fopen(up.cache,"r+b");CHECK(f);
    int first=fgetc(f);rewind(f);CHECK(first>=0&&fputc(first^1,f)!=EOF&&!fclose(f));
    update_poll(1);
    CHECK(!up.phase&&!up.worker&&access(up.cache,F_OK)&&access(up.receipt,F_OK));
    up.next=0;update_poll(1);CHECK(finished());update_poll(1);CHECK(finished());
    update_poll(0);CHECK(packages==3&&up.phase==DOWNLOAD&&access(up.receipt,F_OK));
    update_poll(1);CHECK(up.phase==READY&&!access(up.receipt,F_OK)&&access(up.cache,F_OK));
    f=fopen(up.receipt,"rb");CHECK(f&&fgets(text,sizeof(text),f)&&!strcmp(text,known.version));fclose(f);
    printf("Verified %s for %s. All update modes, cancellation, tampering, idle and replacement passed.\n",known.version,SUFFIX);
    SDL_Quit();return 0;
}
