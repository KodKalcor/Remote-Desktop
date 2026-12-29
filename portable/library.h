/* Local ID book. Never persist an invitation, a screenshot or a password here. */
#include <time.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "rd_catalog.h"
#include <errno.h>
typedef struct { char id[10]; int star,quality; char alias[65]; } LegacyContact;
typedef struct { int layout,quality,history,preview,per_device,touch_prefs; LegacyContact people[24]; } Legacy;
typedef struct { char id[10]; int star,quality; char alias[128],group[64]; uint64_t visit; } Contact;
typedef struct { char id[10]; int quality; } DeviceSetting;
typedef struct { int layout,quality,history,preview,per_device,touch_prefs; DeviceSetting settings[RD_CONTACT_LIMIT]; } Options;
static struct { int layout,quality,history,preview,per_device,touch_prefs; Contact people[RD_CONTACT_LIMIT]; } book={0,1,1,1,1};
static int tab,page,pane,chosen,guide,ask;
static char alias[128],group[64],filter_group[64],newpass[193],repeat[193];
static rd_catalog catalog;
static rd_visit here;
static int catalog_blocked;
static int confirm_password;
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
#ifdef __ANDROID__
    system_bars(night);
#endif
}
/* Never replace a damaged profile or an unsupported newer format. */
static int save_private(const char *file,const void *data,size_t size){
    char path[2048],temp[2048];
    if(profile_path(path,file)||profile_path(temp,"library.tmp"))return -1;
    unlink(temp);
    int fd=open(temp,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0)return -1;
    int bad=write(fd,data,size)!=(ssize_t)size;
    if(close(fd)||bad||rename(temp,path)){unlink(temp);return -1;}
    return 0;
}
/* This is a local owner preference. It must not be synced in the book. */
static void load_login_policy(void){
    char path[2048];
    confirm_password=1;
    if(profile_path(path,"login.mode"))return;
    FILE *f=fopen(path,"rb");
    if(!f){confirm_password=errno!=ENOENT;return;}
    int value=fgetc(f);
    if(value=='0'&&fgetc(f)==EOF&&!ferror(f))confirm_password=0;
    fclose(f);
}
static int store_catalog(const rd_catalog *c){
    size_t n=0;
    char *j=catalog_blocked?NULL:rd_catalog_write(c,&n);
    int rc=j?save_private("catalog.json",j,n):-1;
    free(j);
    if(rc)strcpy(app.status,"Не удалось сохранить адресную книгу");
    return rc;
}
static int load_catalog(void){
    char path[2048];
    if(profile_path(path,"catalog.json"))return -1;
    FILE *f=fopen(path,"rb");
    if(!f)return errno==ENOENT?1:-1;
    char *j=malloc(RD_DAV_LIMIT+1);
    size_t n=j?fread(j,1,RD_DAV_LIMIT+1,f):0;
    int rc=!ferror(f)?rd_catalog_parse(&catalog,j,n):-1;
    free(j);fclose(f);return rc;
}
static int recent_first(const void *p,const void *q){
    const Contact *a=p,*b=q;
    if(a->visit!=b->visit)return a->visit>b->visit?-1:1;
    int order=strcmp(a->group,b->group);
    return order?order:strcmp(a->id,b->id);
}
static void options(Options *o){
    memcpy(o,&book,sizeof(int)*6);
    for(int i=0;i<RD_CONTACT_LIMIT;i++){
        strcpy(o->settings[i].id,book.people[i].id);
        o->settings[i].quality=book.people[i].quality;
    }
}
static void rebuild(const Options *o){
    memset(book.people,0,sizeof(book.people));
    unsigned used=0;
    for(unsigned i=0;i<catalog.count;i++){
        const rd_person *p=&catalog.contacts[i];
        if(p->deleted)continue;
        Contact *c=book.people+used++;
        strcpy(c->id,p->id);strcpy(c->alias,p->name);strcpy(c->group,p->group);
        c->star=p->favorite;c->visit=p->visit;c->quality=book.quality;
        for(int j=0;j<RD_CONTACT_LIMIT;j++)
            if(!memcmp(c->id,o->settings[j].id,10)){c->quality=SDL_clamp(o->settings[j].quality,0,2);break;}
    }
    qsort(book.people,used,sizeof(Contact),recent_first);
}
static void library(int save){
    char path[2048];
    Options o={0};
    if(save){
        options(&o);
        if(save_private("options.v2",&o,sizeof(o)))strcpy(app.status,"Не удалось сохранить настройки");
        return;
    }
    if(profile_path(path,"options.v2"))return;
    FILE *f=fopen(path,"rb");
    if(f){
        if(fread(&o,1,sizeof(o),f)==sizeof(o))memcpy(&book,&o,sizeof(int)*6);
        fclose(f);
    }
    int result=load_catalog();
    if(result<0){catalog_blocked=1;strcpy(app.status,"Проверьте файл адресной книги");return;}
    if(result>0&&!profile_path(path,"contacts.v1")&&(f=fopen(path,"rb"))!=NULL){
        Legacy old;
        int valid=fread(&old,1,sizeof(old),f)==sizeof(old);
        fclose(f);
        if(valid){
            memcpy(&book,&old,sizeof(int)*6);
            uint64_t now=rd_catalog_time();
            for(int i=0;i<24;i++){
                LegacyContact *c=old.people+i;
                c->alias[64]=c->id[9]=0;
                if(rd_catalog_edit(&catalog,c->id,c->alias,"",c->star,0)!=1)continue;
                rd_catalog_find(&catalog,c->id)->visit=now-i;
                strcpy(o.settings[i].id,c->id);o.settings[i].quality=c->quality;
            }
        }
    }
    book.quality=SDL_clamp(book.quality,0,2);
    book.layout=!!book.layout;
    rebuild(&o);
    if(result>0&&catalog.count&&!store_catalog(&catalog))library(1);
}
static int contact(const char *id) {
    for(int i=0;i<RD_CONTACT_LIMIT;i++)if(!strcmp(id,book.people[i].id))return i;
    return -1;
}
static int edit_contact(Contact *c,const char *name,const char *category,int favorite,int remove){
    if(catalog_blocked||rd_catalog_edit(&catalog,c->id,name,category,favorite,remove)<0){
        strcpy(app.status,"Проверьте название и группу");return -1;
    }
    if(remove)*c=(Contact){0};
    else {
        memmove(c->alias,name,strlen(name)+1);
        memmove(c->group,category,strlen(category)+1);
        c->star=favorite;
    }
    return store_catalog(&catalog);
}
static int remember(unsigned access) {
    int index=contact(app.target);
    if(!book.history||catalog_blocked)return index;
    if(index<0&&rd_catalog_edit(&catalog,app.target,"","",0,0)<0)return -1;
    here=(rd_visit){.when=rd_catalog_time(),.access=access};
    strcpy(here.id,app.target);
    rd_catalog_visit(&catalog,&here);
    Options o={0};options(&o);rebuild(&o);store_catalog(&catalog);
    return contact(app.target);
}
static void finish_visit(void){
    if(!here.when)return;
    uint64_t end=rd_catalog_time();
    if(end>here.when)here.seconds=(unsigned)SDL_min((end-here.when)/1000,31536000ULL);
    rd_catalog_visit(&catalog,&here);
    store_catalog(&catalog);
    here=(rd_visit){0};
}
static void clear_visits(void){
    rd_catalog_clear(&catalog);
    for(unsigned i=0;i<RD_CONTACT_LIMIT;i++)book.people[i].visit=0;
    if(!store_catalog(&catalog))strcpy(app.status,"История очищена");
}
static void format_id(char *out,const char *id) {
    snprintf(out,16,"%.3s %.3s %.3s",id,id+3,id+6);
}
static int change_password(const char *pass) {
#ifdef __IPHONEOS__
    if(!pass)return rd_ios_save_key(app.id,NULL);
#else
    char path[2048],tmp[2048];
    if(profile_path(path,"access.v1")||profile_path(tmp,"access.tmp"))return -1;
    if(!pass)return unlink(path);
#endif
    unsigned char key[16]={0};
    int bad=rd_personal_key(app.id,pass,key);
#ifdef __IPHONEOS__
    if(!bad)bad=rd_ios_save_key(app.id,key);
#else
    if(!bad) {
        unlink(tmp);
        int fd=open(tmp,O_CREAT|O_EXCL|O_WRONLY,0600);
        bad=fd<0;
        if(!bad) {
            bad=write(fd,key,16)!=16;
            if(close(fd)||bad||rename(tmp,path)){unlink(tmp);bad=1;}
        }
    }
#endif
    mbedtls_platform_zeroize(key,sizeof(key));return bad;
}
