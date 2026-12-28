/* Two real file state machines connected by an in-memory packet queue. */
#define UNICODE
#define rd_connection_send capture_send
#define rd_resume_peer supports_resume
#include "../src/rd_file.c"
#include "../src/rd_folder.c"
#define CHECK(v) do{if(!(v)){fprintf(stderr,"%s failed at %d, OS error %lu\n",#v,__LINE__,GetLastError());return 1;}}while(0)
static rd_connection src,dst;
static struct packet { int receiver;rd_message_type kind;uint32_t size;uint8_t data[BLOCK]; } packets[8];
static int read_at,write_at;
static unsigned sent;
int supports_resume(const rd_connection *peer){return !!peer;}
int capture_send(rd_connection *c,rd_message_type kind,const void *data,uint32_t size){
    if(size>BLOCK||write_at-read_at>=7)abort();
    struct packet *p=packets+write_at++%8;
    p->receiver=c==&src;p->kind=kind;p->size=size;
    if(kind==RD_MSG_FILE_DATA)sent+=size;
    memcpy(p->data,data,size);return 0;
}
static void silent(const wchar_t *text){(void)text;}
static int exercise(int mode){
    rd_transfer a={0},b={0};
    read_at=write_at=sent=0;
    a.file=CreateFileW(L"source.dat",GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    LARGE_INTEGER size;
    CHECK(a.file!=INVALID_HANDLE_VALUE&&GetFileSizeEx(a.file,&size));
    a.size=b.size=size.QuadPart;
    CHECK(!resume_init(&a));
    wchar_t cwd[MAX_PATH];
    CHECK(GetCurrentDirectoryW(MAX_PATH,cwd));
    swprintf(b.path,MAX_PATH,L"%ls\\received.dat",cwd);
    swprintf(b.partial,MAX_PATH,L"%ls.rdpart",b.path);
    CHECK(open_partial(&b,1,mode!=0)==1);
    if(!mode){
        CHECK(!respond(&dst,NEXT));
    }else{
        CHECK(b.resume->skip==BLOCK);
        uint8_t offset[9]={OFFSET};count_bytes(offset+1,b.resume->skip);
        CHECK(!capture_send(&dst,RD_MSG_FILE_STATE,offset,sizeof(offset)));
    }
    for(int rounds=0;rounds<200&&a.file;rounds++){
        rd_file_tick(&a,&src,silent);rd_file_tick(&b,&dst,silent);
        if(read_at==write_at)continue;
        struct packet *p=packets+read_at++%8;
        if(mode==1&&p->kind==RD_MSG_FILE_STATE&&p->data[0]==PREFIX)p->data[1]^=1;
        CHECK(!rd_file_message(p->receiver?&b:&a,NULL,p->receiver?&dst:&src,p->kind,p->data,p->size,silent));
        if(!mode&&b.offset==BLOCK)break;
    }
    if(!mode)CHECK(a.file&&b.offset==BLOCK);
    if(mode==1)CHECK(!a.file&&!b.file&&sent==0);
    if(mode==2)CHECK(!a.file&&!b.file&&sent==size.QuadPart-BLOCK);
    rd_file_close(&a);rd_file_close(&b);
    CHECK((GetFileAttributesW(L"received.dat")!=INVALID_FILE_ATTRIBUTES)==(mode==2));
    return 0;
}
int main(void){
    CHECK(!exercise(0)&&!exercise(1)&&!exercise(2));
    wchar_t path[MAX_PATH],name[MAX_PATH];
    CHECK(GetFullPathNameW(L"Folder",MAX_PATH,path,NULL));
    rd_transfer job={0};
    CHECK(enqueue_folder(&job,path));
    HANDLE file=NULL;
    int result=0;
    for(int i=0;i<500&&!result;i++){result=rd_folder_ready(&job.folder,&file,name);Sleep(5);}
    CHECK(result==1&&file&&!wcscmp(name,L"Folder.zip"));
    FILE *f=_wfopen(name,L"wb");
    CHECK(f);
    uint8_t buf[4096];DWORD n;
    do{
        CHECK(ReadFile(file,buf,sizeof(buf),&n,NULL));
        CHECK(fwrite(buf,1,n,f)==n);
    }while(n);
    fclose(f);CloseHandle(file);
    CHECK(enqueue_folder(&job,path));
    rd_file_close(&job);
    CHECK(!job.folder);
    puts("Interrupted, mismatched and resumed files, folder ZIP and cancellation passed.");
    return 0;
}
