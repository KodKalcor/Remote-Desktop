/* Mobile documents are explicitly selected with a system picker. The link never
 * receives a path. The file protocol is the same stop-and-wait stream as Windows. */
#define MAX_DOCUMENT (256u * 1024u * 1024u)
enum { PICK_DOCUMENT=1, EXPORT_DOCUMENT, CANCEL_PICK, KEYBOARD_HEIGHT };
int phone_document(int op,const char *path,const char *name,char result[256]);
enum { PICKING=1, UPLOADING, OFFERED, DOWNLOADING, EXPORTING };
static struct {
    int state;
    char path[2048],name[256];
    FILE *f;
    unsigned size,pos;
    Uint32 poll;
} transfer;
static struct {
    unsigned char *jpg;
    unsigned size,frames,allocated,width,height;
    Uint32 next;
    FILE *movie;
    char path[2048];
    struct ClipIndex { uint32_t offset,size; } *index;
} clip;
static int media_temp(char path[2048],const char *ext) {
    char name[96];
    snprintf(name,sizeof(name),"Remote-%llu-%u.%s",(unsigned long long)time(NULL),SDL_GetTicks(),ext);
    return profile_path(path,name);
}
static int safe_name(const char *s) {
    if(!*s||*s=='.'||strpbrk(s,"<>:\"/\\|?*"))return 0;
    for(const unsigned char *p=(const unsigned char*)s;*p;p++) {
        if(*p<32||*p==127)return 0;
        if(*p==0xe2&&((p[1]==0x80&&p[2]>=0xaa&&p[2]<=0xae)||
                      (p[1]==0x81&&p[2]>=0xa6&&p[2]<=0xa9)))return 0;
    }
    return 1;
}
static void media_revoke(void) {
    if(transfer.state==PICKING)phone_document(CANCEL_PICK,NULL,NULL,NULL);
    if(transfer.f)fclose(transfer.f);
    if(transfer.state!=EXPORTING&&*transfer.path)remove(transfer.path);
    memset(&transfer,0,sizeof(transfer));
}
static int media_reply(int state) {
    unsigned char s=state;
    return rd_send(&app,RD_MSG_FILE_STATE,&s,1);
}
static void media_export(const char *path,const char *name) {
    if(phone_document(EXPORT_DOCUMENT,path,name,NULL)<=0) {
        remove(path);tip("Окно сохранения недоступно");return;
    }
    transfer.state=EXPORTING;
    tip("Выберите место сохранения");
}
static void media_pick(void) {
    if(!(app.access&8)){tip("Нужно разрешение «Файлы и текст»");return;}
    if(transfer.state||clip.movie){tip("Завершите запись или передачу");return;}
    if(media_temp(transfer.path,"upload")||phone_document(PICK_DOCUMENT,transfer.path,NULL,NULL)<=0){
        tip("Не удалось открыть список файлов");return;
    }
    transfer.state=PICKING;
}
static void media_poll(void) {
    if((transfer.state!=PICKING&&transfer.state!=EXPORTING)||SDL_GetTicks()-transfer.poll<100)return;
    transfer.poll=SDL_GetTicks();
    char name[256]={0};
    int ready=phone_document(0,NULL,NULL,name);
    if(!ready)return;
    if(transfer.state==EXPORTING||ready<0) {
        if(transfer.state==EXPORTING&&*transfer.path)media_reply(ready<0?3:2);
        tip(ready<0?"Операция отменена":"Файл сохранён");
        media_revoke();return;
    }
    if(safe_name(name)&&(app.access&8)&&(transfer.f=fopen(transfer.path,"rb"))!=NULL) {
        if(!fseek(transfer.f,0,SEEK_END)){
            long length=ftell(transfer.f);
            if(length>=0&&length<=MAX_DOCUMENT&&!fseek(transfer.f,0,SEEK_SET)){
                transfer.size=(unsigned)length;transfer.state=UPLOADING;
                unsigned char packet[264]={0};
                for(int i=0;i<4;i++)packet[7-i]=(unsigned char)(transfer.size>>(8*i));
                strcpy(transfer.name,name);memcpy(packet+8,name,strlen(name));
                rd_send(&app,RD_MSG_FILE_TRANSFER,packet,(unsigned)(8+strlen(name)));
                tip("Ожидание согласия на ПК");return;
            }
        }
    }
    media_revoke();tip("Проверьте имя и размер файла (до 256 МБ)");
}
static int media_next(void) {
    if(transfer.pos<transfer.size)return media_reply(1);
    int ok=!fclose(transfer.f);transfer.f=NULL;
    if(!ok){media_revoke();tip("Ошибка записи файла");return media_reply(3);}
    media_export(transfer.path,transfer.name);
    if(transfer.state!=EXPORTING){media_revoke();return media_reply(3);}
    return 0; /* COMPLETE is sent when the receiver finishes saving. */
}
static void media_accept(int yes) {
    if(transfer.state!=OFFERED)return;
    panel(FILES);
    if(!yes||media_temp(transfer.path,"download")||!(transfer.f=fopen(transfer.path,"wb"))){
        media_revoke();media_reply(0);if(yes)tip("Не удалось открыть файл");return;
    }
    transfer.state=DOWNLOADING;media_next();
}
static int media_packet(int type,const unsigned char *p,unsigned n) {
    if(type==RD_MSG_PRINT_JOB)return media_reply(0);
    if(!(app.access&8))return 0;
    if(type==RD_MSG_FILE_TRANSFER) {
        if(clip.movie||transfer.state||n<=8||n>263||memchr(p+8,0,n-8))return media_reply(0);
        uint64_t size=0;
        for(int i=0;i<8;i++)size=(size<<8)|p[i];
        memcpy(transfer.name,p+8,n-8);transfer.name[n-8]=0;
        if(size>MAX_DOCUMENT||!safe_name(transfer.name))return media_reply(0);
        transfer.state=OFFERED;transfer.size=(unsigned)size;
        tip("Предложен файл. Откройте раздел «Файлы»");return 0;
    }
    if(type==RD_MSG_FILE_STATE&&n==1) {
        if(transfer.state==DOWNLOADING&&*p==3){media_revoke();tip("Передача прервана");return 0;}
        if(transfer.state!=UPLOADING)return 0;
        if(*p!=1){
            tip(*p==2&&transfer.pos==transfer.size?"Файл доставлен":"Передача отменена");media_revoke();return 0;
        }
        unsigned bytes=SDL_min(65536u,transfer.size-transfer.pos);
        unsigned char *buf=bytes?malloc(bytes):NULL;
        if(!buf||fread(buf,1,bytes,transfer.f)!=bytes){free(buf);media_revoke();return media_reply(3);}
        int rc=rd_send(&app,RD_MSG_FILE_DATA,buf,bytes);
        free(buf);transfer.pos+=bytes;return rc;
    }
    if(type==RD_MSG_FILE_DATA&&transfer.state==DOWNLOADING){
        if(!n||n>262144||n>transfer.size-transfer.pos||fwrite(p,1,n,transfer.f)!=n){
            media_revoke();return media_reply(3);
        }
        transfer.pos+=n;return media_next();
    }
    return 0;
}
/* Store only the last received JPEG. AVI is written at 8 fps with the same
 * compressed image for idle periods. No second decoder or screen capture. */
static void little(FILE *f,uint32_t v){
    uint32_t le=SDL_SwapLE32(v);fwrite(&le,4,1,f);
}
static void clip_header(FILE *f,unsigned length,unsigned data_length) {
    unsigned w=clip.width,h=clip.height,bytes=w*h*3;
    fwrite("RIFF",1,4,f);little(f,length-8);
    fwrite("AVI LIST",1,8,f);little(f,192);fwrite("hdrlavih",1,8,f);little(f,56);
    uint32_t header[]={125000,0,0,16,clip.frames,0,1,bytes,w,h,0,0,0,0};
    for(int i=0;i<14;i++)little(f,header[i]);
    fwrite("LIST",1,4,f);little(f,116);fwrite("strlstrh",1,8,f);little(f,56);
    fwrite("vidsMJPG",1,8,f);
    uint32_t stream[]={0,0,0,1,8,0,clip.frames,bytes,0xffffffff,0,0,w|(h<<16)};
    for(int i=0;i<12;i++)little(f,stream[i]);
    fwrite("strf",1,4,f);little(f,40);little(f,40);little(f,w);little(f,h);little(f,0x00180001);
    fwrite("MJPG",1,4,f);little(f,bytes);
    for(int i=0;i<4;i++)little(f,0);
    fwrite("LIST",1,4,f);little(f,data_length);fwrite("movi",1,4,f);
}
static void finish_movie(void) {
    FILE *f=clip.movie;if(!f)return;
    long pos=ftell(f);
    fwrite("idx1",1,4,f);little(f,clip.frames*16);
    for(unsigned i=0;i<clip.frames;i++){
        fwrite("00dc",1,4,f);little(f,16);little(f,clip.index[i].offset);little(f,clip.index[i].size);
    }
    long length=ftell(f);
    int ok=length>224&&pos>=224&&clip.frames&&!ferror(f)&&!fseek(f,0,SEEK_SET);
    if(ok)clip_header(f,(unsigned)length,(unsigned)pos-220);
    if(ferror(f))ok=0;
    if(fclose(f))ok=0;
    clip.movie=NULL;free(clip.index);clip.index=NULL;clip.frames=clip.allocated=0;
    if(!ok){remove(clip.path);tip("Не удалось записать сеанс");}
    else media_export(clip.path,"Remote-Desktop.avi");
}
static void movie_tick(void) {
    if(!clip.movie||!clip.jpg||(Sint32)(SDL_GetTicks()-clip.next)<0)return;
    long pos=ftell(clip.movie);
    if(pos<0||pos>=512L*1024*1024){finish_movie();return;}
    if(clip.frames>=clip.allocated) {
        void *ptr=realloc(clip.index,(clip.allocated+256)*sizeof(*clip.index));
        if(!ptr){finish_movie();return;}
        clip.allocated+=256;clip.index=ptr;
    }
    clip.index[clip.frames++]=(struct ClipIndex){(uint32_t)pos-220,clip.size};
    fwrite("00dc",1,4,clip.movie);little(clip.movie,clip.size);
    fwrite(clip.jpg,1,clip.size,clip.movie);
    if(clip.size%2)fputc(0,clip.movie);
    clip.next+=125;
    if(ferror(clip.movie))finish_movie();
}
static void media_capture(int movie) {
    if(movie&&clip.movie){finish_movie();return;}
    if(!clip.jpg||transfer.state||clip.movie){tip("Дождитесь кадра и окончания передачи");return;}
    char path[2048];
    if(media_temp(path,movie?"avi":"jpg"))return;
    FILE *f=fopen(path,"wb");
    if(!f){tip("Не удалось открыть файл");return;}
    if(movie) {
        strcpy(clip.path,path);clip.width=app.w;clip.height=app.h;
        clip.movie=f;clip.next=SDL_GetTicks();clip_header(f,224,4);movie_tick();
        tip("Идёт запись без звука");return;
    }
    int ok=fwrite(clip.jpg,1,clip.size,f)==clip.size;
    if(fclose(f)||!ok){remove(path);tip("Ошибка сохранения снимка");return;}
    media_export(path,"Remote-Desktop.jpg");
}
static void media_frame(const unsigned char *p,unsigned n) {
    if(clip.movie&&(clip.width!=app.w||clip.height!=app.h))finish_movie();
    unsigned char *jpeg=realloc(clip.jpg,n);
    if(!jpeg){free(clip.jpg);clip.jpg=NULL;clip.size=0;return;}
    memcpy(jpeg,p,n);clip.jpg=jpeg;clip.size=n;
    ph.frame_count++;
}
static void media_stop(void) {
    media_revoke();finish_movie();free(clip.jpg);
    memset(&clip,0,sizeof(clip));memset(&transfer,0,sizeof(transfer));
}
