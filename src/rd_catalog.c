#include "rd_catalog.h"
#include <yyjson.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/base64.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/time.h>
#endif

uint64_t rd_catalog_time(void){
#ifdef _WIN32
    FILETIME t;GetSystemTimeAsFileTime(&t);
    return ((((uint64_t)t.dwHighDateTime<<32)|t.dwLowDateTime)-116444736000000000ULL)/10000;
#else
    struct timeval t;gettimeofday(&t,NULL);
    return (uint64_t)t.tv_sec*1000+t.tv_usec/1000;
#endif
}
static int valid_id(const char *id){
    return id&&strlen(id)==9&&strspn(id,"0123456789")==9;
}
static int clean_label(const char *s,size_t cap){
    if(!s||strlen(s)>=cap)return 0;
    for(const unsigned char *p=(const unsigned char *)s;*p;p++){
        if(*p<32||*p==127)return 0;
        if(*p==0xe2&&((p[1]==0x80&&p[2]>=0xaa&&p[2]<=0xae)||
                      (p[1]==0x81&&p[2]>=0xa6&&p[2]<=0xa9)))return 0;
    }
    return 1;
}
rd_person *rd_catalog_find(rd_catalog *data,const char *id){
    if(!data||!valid_id(id))return NULL;
    for(unsigned i=0;i<data->count;i++)if(!strcmp(data->contacts[i].id,id))return data->contacts+i;
    return NULL;
}
static uint64_t later(uint64_t old){
    uint64_t now=rd_catalog_time();
    return now>old?now:old+1;
}
int rd_catalog_edit(rd_catalog *c,const char *id,const char *name,const char *group,int favorite,int remove){
    if(!c||!valid_id(id)||!clean_label(name,128)||!clean_label(group,64))return -1;
    rd_person *p=rd_catalog_find(c,id);
    if(!p){
        if(c->count>=RD_CONTACT_LIMIT)return -1;
        p=c->contacts+c->count++;
        memset(p,0,sizeof(*p));strcpy(p->id,id);
    }else if(p->deleted==!!remove&&(remove||(!strcmp(name,p->name)&&!strcmp(group,p->group)&&p->favorite==!!favorite)))return 0;
    p->changed=later(p->changed);
    p->deleted=!!remove;p->favorite=!remove&&favorite;
    if(remove){p->name[0]=p->group[0]=0;p->visit=0;}
    else {
        memmove(p->name,name,strlen(name)+1);
        memmove(p->group,group,strlen(group)+1);
    }
    return 1;
}
static int valid_time(uint64_t v){
    return v&&v<=rd_catalog_time()+86400000ULL;
}
int rd_catalog_visit(rd_catalog *c,const rd_visit *v){
    if(!c||!v||!valid_id(v->id)||!valid_time(v->when)||v->seconds>31536000||v->access>255)return -1;
    if(v->when<=c->cleared)return 0;
    unsigned i=0;
    while(i<c->used){
        rd_visit *old=c->history+i;
        int order=strcmp(v->id,old->id);
        if(v->when==old->when&&!order){
            if(old->seconds<v->seconds||(old->seconds==v->seconds&&old->access<v->access))*old=*v;
            return 0;
        }
        if(v->when>old->when||(v->when==old->when&&order<0))break;
        i++;
    }
    if(i==RD_HISTORY_LIMIT)return 0;
    if(c->used<RD_HISTORY_LIMIT)c->used++;
    memmove(c->history+i+1,c->history+i,(c->used-i-1)*sizeof(*v));
    c->history[i]=*v;
    rd_person *p=rd_catalog_find(c,v->id);
    if(p&&!p->deleted&&p->visit<v->when)p->visit=v->when;
    return 1;
}
void rd_catalog_clear(rd_catalog *c){
    uint64_t latest=c->used?c->history[0].when:0;
    c->cleared=later(latest>c->cleared?latest:c->cleared);
    memset(c->history,0,sizeof(c->history));c->used=0;
    for(unsigned i=0;i<c->count;i++)c->contacts[i].visit=0;
}
static int compare_person(const rd_person *a,const rd_person *b){
    if(a->changed!=b->changed)return a->changed>b->changed?1:-1;
    if(a->deleted!=b->deleted)return a->deleted-b->deleted;
    if(a->favorite!=b->favorite)return a->favorite-b->favorite;
    int x=strcmp(a->group,b->group);
    return x?x:strcmp(a->name,b->name);
}
int rd_catalog_merge(rd_catalog *a,const rd_catalog *b){
    unsigned add=0;
    for(unsigned i=0;i<b->count;i++)if(!rd_catalog_find(a,b->contacts[i].id))add++;
    if(add+a->count>RD_CONTACT_LIMIT)return -1;
    if(a->cleared<b->cleared)a->cleared=b->cleared;
    for(unsigned i=0;i<b->count;i++){
        const rd_person *p=b->contacts+i;
        rd_person *old=rd_catalog_find(a,p->id);
        if(!old){a->contacts[a->count++]=*p;continue;}
        uint64_t latest=p->visit>old->visit?p->visit:old->visit;
        if(compare_person(p,old)>0)*old=*p;
        old->visit=old->deleted?0:latest;
    }
    while(a->used&&a->history[a->used-1].when<=a->cleared)a->used--;
    for(unsigned i=0;i<a->count;i++)if(a->contacts[i].visit<=a->cleared)a->contacts[i].visit=0;
    for(unsigned i=0;i<b->used;i++)rd_catalog_visit(a,b->history+i);
    return 0;
}
static int text_field(yyjson_val *obj,const char *name,char *out,size_t cap){
    yyjson_val *value=yyjson_obj_get(obj,name);
    const char *s=yyjson_get_str(value);
    if(!clean_label(s,cap)||strlen(s)!=yyjson_get_len(value))return 0;
    strcpy(out,s);return 1;
}
static int number(yyjson_val *o,const char *key,uint64_t *n){
    yyjson_val *v=yyjson_obj_get(o,key);
    if(!yyjson_is_uint(v))return 0;
    *n=yyjson_get_uint(v);return 1;
}
static int flag(yyjson_val *o,const char *key,int *n){
    yyjson_val *v=yyjson_obj_get(o,key);
    if(!yyjson_is_bool(v))return 0;
    *n=yyjson_get_bool(v);return 1;
}
int rd_catalog_parse(rd_catalog *out,const char *buf,size_t n){
    if(!out||!buf||!n||n>RD_DAV_LIMIT)return -1;
    yyjson_doc *doc=yyjson_read(buf,n,0);
    if(!doc)return -1;
    rd_catalog *data=calloc(1,sizeof(*data));
    yyjson_val *obj=yyjson_doc_get_root(doc),*contacts=yyjson_obj_get(obj,"contacts"),
               *history=yyjson_obj_get(obj,"history"),*item;
    int rc=-1;
    size_t i,total;
    uint64_t version;
    if(!data||yyjson_obj_size(obj)!=4||!number(obj,"schema",&version)||version!=1||
       !number(obj,"cleared",&data->cleared)||(data->cleared&&!valid_time(data->cleared))||
       !yyjson_is_arr(contacts)||yyjson_arr_size(contacts)>RD_CONTACT_LIMIT||
       !yyjson_is_arr(history)||yyjson_arr_size(history)>RD_HISTORY_LIMIT)goto done;
    yyjson_arr_foreach(contacts,i,total,item){
        rd_person *p=data->contacts+data->count;
        if(yyjson_obj_size(item)!=7||
           !text_field(item,"id",p->id,sizeof(p->id))||!valid_id(p->id)||rd_catalog_find(data,p->id)||
           !text_field(item,"name",p->name,sizeof(p->name))||
           !text_field(item,"group",p->group,sizeof(p->group))||
           !number(item,"changed",&p->changed)||!valid_time(p->changed)||
           !number(item,"visit",&p->visit)||(p->visit&&!valid_time(p->visit))||
           !flag(item,"favorite",&p->favorite)||!flag(item,"deleted",&p->deleted)||
           (p->deleted&&(p->favorite||*p->name||*p->group||p->visit)))goto done;
        if(p->visit<=data->cleared)p->visit=0;
        data->count++;
    }
    yyjson_arr_foreach(history,i,total,item){
        rd_visit v={0};uint64_t seconds,access;
        if(yyjson_obj_size(item)!=4||!text_field(item,"id",v.id,sizeof(v.id))||!valid_id(v.id)||
           !number(item,"when",&v.when)||!number(item,"seconds",&seconds)||seconds>31536000||
           !number(item,"access",&access)||access>255)goto done;
        v.seconds=(unsigned)seconds;v.access=(unsigned)access;
        if(rd_catalog_visit(data,&v)<0)goto done;
    }
    *out=*data;rc=0;
done:
    free(data);yyjson_doc_free(doc);return rc;
}
static int compare_id(const void *p,const void *q){
    const rd_person *const *a=p,*const *b=q;
    return strcmp((*a)->id,(*b)->id);
}
char *rd_catalog_write(const rd_catalog *data,size_t *size){
    if(!data||data->count>RD_CONTACT_LIMIT||data->used>RD_HISTORY_LIMIT)return NULL;
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);
    if(!doc)return NULL;
    yyjson_mut_val *root=yyjson_mut_obj(doc);
    char *result=NULL;
    if(!root)goto done;
    yyjson_mut_doc_set_root(doc,root);
    if(!yyjson_mut_obj_add_uint(doc,root,"schema",1)||!yyjson_mut_obj_add_uint(doc,root,"cleared",data->cleared))goto done;
    yyjson_mut_val *contacts=yyjson_mut_obj_add_arr(doc,root,"contacts"),*history=yyjson_mut_obj_add_arr(doc,root,"history");
    if(!contacts||!history)goto done;
    const rd_person *order[RD_CONTACT_LIMIT];
    for(unsigned i=0;i<data->count;i++)order[i]=data->contacts+i;
    qsort(order,data->count,sizeof(order[0]),compare_id);
    for(unsigned i=0;i<data->count;i++){
        const rd_person *p=order[i];
        yyjson_mut_val *o=yyjson_mut_arr_add_obj(doc,contacts);
        if(!o||!yyjson_mut_obj_add_str(doc,o,"id",p->id)||!yyjson_mut_obj_add_str(doc,o,"name",p->name)||
           !yyjson_mut_obj_add_str(doc,o,"group",p->group)||!yyjson_mut_obj_add_bool(doc,o,"favorite",!!p->favorite)||
           !yyjson_mut_obj_add_bool(doc,o,"deleted",!!p->deleted)||!yyjson_mut_obj_add_uint(doc,o,"changed",p->changed)||
           !yyjson_mut_obj_add_uint(doc,o,"visit",p->visit))goto done;
    }
    for(unsigned i=0;i<data->used;i++){
        const rd_visit *v=data->history+i;
        yyjson_mut_val *o=yyjson_mut_arr_add_obj(doc,history);
        if(!o||!yyjson_mut_obj_add_str(doc,o,"id",v->id)||!yyjson_mut_obj_add_uint(doc,o,"when",v->when)||
           !yyjson_mut_obj_add_uint(doc,o,"seconds",v->seconds)||!yyjson_mut_obj_add_uint(doc,o,"access",v->access))goto done;
    }
    result=yyjson_mut_write(doc,0,size);
done:
    yyjson_mut_doc_free(doc);return result;
}

int rd_dav_valid(const rd_dav *a){
    if(!a||!memchr(a->folder,0,sizeof(a->folder))||!memchr(a->user,0,sizeof(a->user))||
       !memchr(a->secret,0,sizeof(a->secret))||strncmp(a->folder,"https://",8)||!*a->user||!*a->secret||
       !clean_label(a->folder,sizeof(a->folder))||!clean_label(a->user,sizeof(a->user))||
       !clean_label(a->secret,sizeof(a->secret))||strchr(a->user,':')||
       strpbrk(a->folder,"\\\"?#@ \t\r\n{}<>"))return 0;
    const char *host=a->folder+8,*path=strchr(host,'/');
    size_t authority=path?(size_t)(path-host):strlen(host);
    if(!authority||authority>255)return 0;
    const char *p=host;
    if(*p=='['){
        p++;
        const char *end=strchr(p,']');
        if(!end||end<=p||end>host+authority||strspn(p,"0123456789abcdefABCDEF:.")!=(size_t)(end-p))return 0;
        p=end+1;
    }else{
        while(p<host+authority&&*p!=':'){
            if(!isalnum((unsigned char)*p)&&*p!='.'&&*p!='-')return 0;
            p++;
        }
        if(p==host)return 0;
    }
    if(p<host+authority){
        if(*p++!=':'||p==host+authority||host+authority-p>5)return 0;
        unsigned port=0;
        while(p<host+authority){
            if(!isdigit((unsigned char)*p))return 0;
            port=port*10+(unsigned)(*p++-'0');
        }
        if(!port||port>65535)return 0;
    }
    if(path)for(p=path;*p;p++)if(*p=='%'){
        if(!isxdigit((unsigned char)p[1])||!isxdigit((unsigned char)p[2]))return 0;
        p+=2;
    }
    return 1;
}
int rd_dav_basic(const rd_dav *a,char out[640]){
    if(!rd_dav_valid(a))return -1;
    char pair[450];
    size_t written=0;
    int n=snprintf(pair,sizeof(pair),"%s:%s",a->user,a->secret);
    strcpy(out,"Basic ");
    int rc=mbedtls_base64_encode((unsigned char *)out+6,634,&written,(unsigned char *)pair,(size_t)n);
    mbedtls_platform_zeroize(pair,sizeof(pair));
    return rc;
}
int rd_dav_etag(const char *tag){
    size_t n=tag?strlen(tag):0;
    if(n<2||n>=192||tag[0]!='"'||tag[n-1]!='"')return 0;
    for(size_t i=1;i+1<n;i++)if(tag[i]<'!'||tag[i]=='"'||tag[i]>'~')return 0;
    return 1;
}
const char *rd_sync_status(int code){
    static const char *messages[]={
        "Синхронизация завершена","Укажите HTTPS, логин и пароль приложения",
        "Нет связи с WebDAV. Проверьте адрес и сертификат","Проверьте логин, пароль и права на папку",
        "Проверьте путь к папке WebDAV","Книга изменилась. Повторите синхронизацию",
        "Превышен размер адресной книги","Формат книги не поддерживается",
        "Для записи сервер должен вернуть ETag","Не удалось записать локальные данные"};
    return code>=0&&(unsigned)code<sizeof(messages)/sizeof(*messages)?messages[code]:messages[RD_SYNC_NETWORK];
}
static int http_problem(int code){
    if(code==401||code==403)return RD_SYNC_AUTH;
    if(code==404||code==409||code==405||code==301||code==302||code==307||code==308)return RD_SYNC_RESOURCE;
    if(code==412)return RD_SYNC_CHANGED;
    if(code==413||code==507)return RD_SYNC_LIMIT;
    return RD_SYNC_NETWORK;
}
/* Compare-and-swap on a single existing WebDAV directory. A racing writer
 * gets a fresh GET and a new merge. Failed calls leave the caller untouched. */
int rd_sync_run(const rd_dav *account,rd_catalog *data,rd_http_fn request,void *ctx){
    if(!rd_dav_valid(account)||!data||!request)return RD_SYNC_CONFIG;
    char url[1100];
    size_t n=strlen(account->folder);
    snprintf(url,sizeof(url),"%s%s" RD_DAV_FILE,account->folder,account->folder[n-1]=='/'?"":"/");
    char *bytes=malloc(RD_DAV_LIMIT+1);
    rd_catalog *merged=calloc(1,sizeof(*merged));
    int result=RD_SYNC_LOCAL;
    if(!bytes||!merged)goto end;
    for(int attempt=0;attempt<3;attempt++){
        size_t used=0;char etag[192]={0};
        int status=request(ctx,account,url,NULL,0,bytes,&used,etag);
        if(used>RD_DAV_LIMIT){result=RD_SYNC_LIMIT;break;}
        if(status==404){
            *merged=*data;
            strcpy(etag,"*");
        }else if(status==200){
            if(rd_catalog_parse(merged,bytes,used)){result=RD_SYNC_INVALID;break;}
            if(rd_catalog_merge(merged,data)){result=RD_SYNC_LIMIT;break;}
        }else{result=http_problem(status);break;}
        char *payload=rd_catalog_write(merged,&n);
        if(!payload||n>RD_DAV_LIMIT){free(payload);result=RD_SYNC_LIMIT;break;}
        if(status==200&&n==used&&!memcmp(bytes,payload,n)){
            free(payload);*data=*merged;result=RD_SYNC_OK;break;
        }
        if(status==200&&!rd_dav_etag(etag)){free(payload);result=RD_SYNC_UNSAFE;break;}
        status=request(ctx,account,url,payload,n,bytes,&used,etag);
        free(payload);
        if(status==200||status==201||status==204){*data=*merged;result=RD_SYNC_OK;break;}
        result=http_problem(status);
        if(status!=412)break;
    }
end:
    free(bytes);free(merged);return result;
}
