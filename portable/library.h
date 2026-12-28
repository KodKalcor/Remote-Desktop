/* Local ID book. Never persist an invitation, a screenshot or a password here. */
#include <time.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
typedef struct { char id[10]; int star,quality; char alias[65]; } Contact;
static struct { int layout,quality,history,preview,per_device,touch_prefs; Contact people[24]; } book={0,1,1,1,1,0,{{0}}};
static int tab,page,pane,chosen,guide,ask;
static char alias[65],newpass[193],repeat[193];
static int profile_path(char out[2048],const char *name) {
    char *dir=SDL_GetPrefPath("KodKalcor","RemoteDesktop");
    if(!dir)return -1;
    int n=snprintf(out,2048,"%s%s",dir,name);
    SDL_free(dir);
    return n<0||n>=2048?-1:0;
}
static void appearance(int save){
    char path[2048];
    if(profile_path(path,"theme"))return;
    FILE *f=fopen(path,save?"wb":"rb");
    if(!f)return;
    if(save)fputc(night?'1':'0',f);
    else night=fgetc(f)=='1';
    fclose(f);
}
static void library(int save) {
    char path[2048];
    if(profile_path(path,"contacts.v1"))return;
    FILE *f=fopen(path,save?"wb":"rb");if(!f)return;
    if(save)fwrite(&book,1,sizeof(book),f);
    else {
        unsigned char data[sizeof(book)];
        if(fread(data,1,sizeof(data),f)==sizeof(data)) {
            memcpy(&book,data,sizeof(book));
            for(int i=0;i<24;i++) {
                Contact *c=book.people+i;
                c->alias[64]=c->id[9]=0;
                if(strspn(c->id,"0123456789")!=9)*c=(Contact){0};
                c->quality=SDL_clamp(c->quality,0,2);
            }
            book.quality=SDL_clamp(book.quality,0,2);
            book.layout=!!book.layout;
        }
    }
    fclose(f);
}
static int contact(const char *id) {
    for(int i=0;i<24;i++)if(!strcmp(id,book.people[i].id))return i;
    return -1;
}
static int remember(void) {
    int index=contact(app.target);
    if(!book.history&&index<0)return -1;
    Contact c={.quality=book.quality};
    if(index>=0)c=book.people[index];
    else {
        for(index=23;index>=0&&book.people[index].star;index--){}
        if(index<0)return -1;
        memcpy(c.id,app.target,10);
    }
    memmove(book.people+1,book.people,index*sizeof(c));book.people[0]=c;library(1);return 0;
}
static void format_id(char *out,const char *id) {
    snprintf(out,16,"%.3s %.3s %.3s",id,id+3,id+6);
}
static int change_password(const char *pass) {
    char path[2048],tmp[2048];
    if(profile_path(path,"access.v1")||profile_path(tmp,"access.tmp"))return -1;
    if(!pass)return unlink(path);
    unsigned char key[16]={0};
    int bad=rd_personal_key(app.id,pass,key);
    if(!bad) {
        unlink(tmp);
        int fd=open(tmp,O_CREAT|O_EXCL|O_WRONLY,0600);
        bad=fd<0;
        if(!bad) {
            bad=write(fd,key,16)!=16;
            if(close(fd)||bad||rename(tmp,path)){unlink(tmp);bad=1;}
        }
    }
    mbedtls_platform_zeroize(key,sizeof(key));return bad;
}
