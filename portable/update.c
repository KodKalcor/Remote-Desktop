#include "portable.h"
#include "update.h"
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#if defined(__ANDROID__)
#include <jni.h>
#include <android/log.h>
#define SUFFIX "android-arm64.apk"
static int android(int op,const char *url,const char *path,int max){
    JNIEnv *e=SDL_AndroidGetJNIEnv();jobject activity=SDL_AndroidGetActivity();
    if(!e||!activity)return -1;
    jclass c=(*e)->GetObjectClass(e,activity);
    jmethodID m=(*e)->GetMethodID(e,c,"updatePackage","(ILjava/lang/String;Ljava/lang/String;I)I");
    jstring a=(*e)->NewStringUTF(e,url),b=(*e)->NewStringUTF(e,path);
    int rc=m&&a&&b?(*e)->CallIntMethod(e,activity,m,op,a,b,max):-1;
    if((*e)->ExceptionCheck(e)){(*e)->ExceptionClear(e);rc=-1;}
    (*e)->DeleteLocalRef(e,a);(*e)->DeleteLocalRef(e,b);
    (*e)->DeleteLocalRef(e,c);(*e)->DeleteLocalRef(e,activity);return rc;
}
static int fetch(const char *url,const char *path,unsigned limit){return android(0,url,path,limit);}
#elif defined(__IPHONEOS__)
#define SUFFIX "ios-device-arm64-unsigned.zip"
extern int ios_channel(const char *url,const char *path,unsigned limit);
#define fetch ios_channel
#else
#include <spawn.h>
#include <sys/wait.h>
#include <dirent.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <crt_externs.h>
#define ENVIRONMENT (*_NSGetEnviron())
#define SUFFIX "macos-universal.zip"
#else
extern char **environ;
#define ENVIRONMENT environ
#define SUFFIX "linux-x86_64.tar.gz"
#endif
static int run(char *const args[]){
    pid_t pid;
    if(posix_spawn(&pid,args[0],NULL,NULL,args,ENVIRONMENT))return -1;
    int status=0;
    while(waitpid(pid,&status,0)<0)if(errno!=EINTR)return -1;
    return WIFEXITED(status)&&WEXITSTATUS(status)==0?0:-1;
}
static int fetch(const char *url,const char *path,unsigned limit){
    char size[20];snprintf(size,sizeof(size),"%u",limit);
    char *args[]={"/usr/bin/curl","-q","--silent","--fail","--proto","=https","--proto-redir","=https",
         "--location","--max-redirs","4","--connect-timeout","10","--max-time","120",
         "--max-filesize",size,"--output",(char*)path,(char*)url,NULL};
    return run(args);
}
static char restart_path[PATH_MAX];
static int apply_desktop(const char *file){
    if(getuid()!=geteuid()||geteuid()==0)return -1;
    char executable[PATH_MAX],dir[PATH_MAX],stage[PATH_MAX],next[PATH_MAX];
#if defined(__APPLE__)
    uint32_t cap=sizeof(executable);
    if(_NSGetExecutablePath(executable,&cap)||!realpath(executable,restart_path))return -1;
#else
    if(!realpath("/proc/self/exe",restart_path))return -1;
#endif
    strcpy(executable,restart_path);
#if defined(__APPLE__)
    char *tail=strstr(executable,"/Contents/MacOS/RemoteDesktop");
    if(!tail||tail[sizeof("/Contents/MacOS/RemoteDesktop")-1]||strstr(executable,"/AppTranslocation/"))return -1;
    *tail=0;
#else
    const char *leaf=strrchr(executable,'/');
    if(!leaf||strcmp(leaf,"/RemoteDesktop"))return -1;
#endif
    struct stat st;
    if(lstat(executable,&st)||st.st_uid!=getuid())return -1;
    strcpy(dir,executable);
    char *p=strrchr(dir,'/');
    if(!p||p==dir)return -1;
    *p=0;
    if(strlen(dir)>PATH_MAX-90)return -1;
    snprintf(stage,sizeof(stage),"%s/.rd-update-XXXXXX",dir);
    if(!mkdtemp(stage))return -1;
    int ok=0;
#if defined(__APPLE__)
    snprintf(next,sizeof(next),"%s/RemoteDesktop.app",stage);
    char *args[]={"/usr/bin/ditto","-x","-k",(char*)file,stage,NULL};
    char check[PATH_MAX];
    snprintf(check,sizeof(check),"%s/Contents/MacOS/RemoteDesktop",next);
    if(!run(args)&&!access(check,X_OK)&&!renamex_np(next,executable,RENAME_SWAP))ok=1;
    extern void rd_cleanup_bundle(const char *path);
    rd_cleanup_bundle(next);
#else
    snprintf(next,sizeof(next),"%s/RemoteDesktop",stage);
    char *args[]={"/usr/bin/tar","--no-same-owner","-xzf",(char*)file,"-C",stage,"RemoteDesktop",NULL};
    if(!run(args)&&!lstat(next,&st)&&S_ISREG(st.st_mode)&&!chmod(next,0755)&&!rename(next,executable))ok=1;
    if(!ok)unlink(next);
#endif
    rmdir(stage);return ok?0:-1;
}
#endif
enum { CHECKING=1, DOWNLOAD, APPROVAL, READY };
static struct {
    char config[2048],cache[2048],receipt[2048],info[256];
    SDL_Thread *worker;
    int phase,mode,manual,cancel,notify,retry;
    Uint64 next,notice_until;
    rd_release release;
} up;
static SDL_atomic_t completed;
static int fetch_part(void *unused){
    (void)unused;
    int meta=up.phase==CHECKING;
    int fd=open(up.cache,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0)return -3;
    close(fd);
#ifdef RD_TEST_UPDATE
    int rc_fetch=test_fetch(meta?RD_CHANNEL:up.release.url,up.cache,meta?RD_MANIFEST_MAX:up.release.size);
#else
    int rc_fetch=fetch(meta?RD_CHANNEL:up.release.url,up.cache,meta?RD_MANIFEST_MAX:up.release.size);
#endif
    if(rc_fetch){
        unlink(up.cache);return -2;
    }
    FILE *f=fopen(up.cache,"rb");
    if(!f){unlink(up.cache);return -3;}
    int rc;
    if(meta){
        char b[RD_MANIFEST_MAX+1];size_t n=fread(b,1,sizeof(b),f);
        rc=rd_check_release(RD_VERSION,SUFFIX,b,n,&up.release);
    }else rc=rd_package_matches(&up.release,f)?1:-1;
    fclose(f);
    if(meta||rc!=1)unlink(up.cache);
    return rc;
}
static int work(void *unused){
    int rc=fetch_part(unused);
    SDL_AtomicSet(&completed,1);
    return rc;
}
static void say(const char *s){SDL_strlcpy(up.info,s,sizeof(up.info));}
static void start(int phase){
    up.phase=phase;
    up.next=SDL_GetTicks64()+6ULL*60*60*1000;
    say(phase==CHECKING?"Проверка обновлений…":"Загрузка и проверка пакета…");
    up.worker=SDL_CreateThread(work,"Update",NULL);
    if(!up.worker){say("Не удалось запустить проверку");up.phase=0;}
}
int update_mode(void){return up.mode;}
const char *update_status(void){return up.info;}
const char *update_notice(void){
    return up.notice_until&&SDL_GetTicks64()<up.notice_until?"Установлена новая версия " RD_VERSION:NULL;
}
void update_set(int mode){
    if(mode<0||mode>2||up.mode==mode||!*up.config)return;
    FILE *f=fopen(up.config,"wb");
    if(!f){say("Не удалось сохранить выбор");return;}
    int stored=fputc('0'+mode,f)!=EOF;
    if(fclose(f)||!stored){say("Не удалось сохранить выбор");return;}
    if(up.worker)up.cancel=1;
    else if(up.phase!=READY)up.phase=0;
    up.mode=mode;up.next=0;up.manual=up.retry=0;say("Настройка сохранена");
}
int update_pending(void){return up.phase==APPROVAL;}
void update_now(void){
    if(!*up.config||up.phase)return;
    up.manual=1;start(CHECKING);
}
static void load_update(const char *base){
    if(!base||strlen(base)>1940)return;
    snprintf(up.config,sizeof(up.config),"%supdate-mode",base);
    snprintf(up.cache,sizeof(up.cache),"%supdate-%ld.tmp",base,(long)getpid());
    snprintf(up.receipt,sizeof(up.receipt),"%supdate-ready",base);
    unlink(up.cache);
#ifndef __IPHONEOS__
    up.mode=RD_UPDATE_AUTO;
#endif
    FILE *f=fopen(up.config,"rb");
    if(f){int mode=fgetc(f)-'0';fclose(f);if(mode>=0&&mode<=2)up.mode=mode;}
    up.notify=0;up.notice_until=0;
    f=fopen(up.receipt,"rb");
    if(f){
        char v[32]={0};
        up.notify=fgets(v,sizeof(v),f)&&!strcmp(v,RD_VERSION);
        fclose(f);
        if(!up.notify)unlink(up.receipt);
    }
    up.next=SDL_GetTicks64()+7000;
    say("Источник обновлений — GitHub");
}
void update_begin(void){
    char *base=SDL_GetPrefPath("KodKalcor","RemoteDesktop");
    load_update(base);
    SDL_free(base);
}
void update_decide(int accept){
    if(up.phase!=APPROVAL)return;
    if(!accept){say("Установка отложена");up.phase=up.manual=0;return;}
#ifdef __IPHONEOS__
    SDL_OpenURL(RD_RELEASE_PAGE);
    up.phase=0;say("Для установки требуется подпись Apple");
#else
    up.manual=1;start(DOWNLOAD);
#endif
}
void update_poll(int idle){
    if(!idle||!*up.config)return;
    if(up.notify){
        up.notify=0;
        unlink(up.receipt);
        up.notice_until=SDL_GetTicks64()+12000;
        say("Установлена новая версия " RD_VERSION);
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_INFO,"RDUpdate","Installed release %s",RD_VERSION);
#endif
    }
    if(!up.phase){
        if(rd_update_due(up.mode,0,idle,SDL_GetTicks64(),up.next))start(CHECKING);
        return;
    }
    if(!up.worker||SDL_AtomicGet(&completed)==0)return;
    int rc;
    SDL_WaitThread(up.worker,&rc);up.worker=NULL;SDL_AtomicSet(&completed,0);
    int phase=up.phase;
    up.phase=0;
    if(up.cancel){up.cancel=0;unlink(up.cache);return;}
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO,"RDUpdate","%s result %d",phase==CHECKING?"Channel":"Package",rc);
#endif
    if(rc<=0){
        if(!rc)say("Установлена актуальная версия");
        else if(rc==-2)say("Нет связи с GitHub. Повторите проверку");
        else if(rc==-3)say("Нет доступа к папке обновлений");
        else say(phase==CHECKING?"Подпись списка не прошла проверку":"Пакет не прошёл проверку");
        if(rc==-2&&phase==CHECKING&&!up.manual&&up.mode!=RD_UPDATE_NEVER&&up.retry<2){
            up.next=SDL_GetTicks64()+(up.retry?300000:60000);
            up.retry++;
        }else up.retry=0;
        up.manual=0;return;
    }
    up.retry=0;
    if(phase==CHECKING){
#if !defined(__IPHONEOS__)
        if(!up.manual&&up.mode==RD_UPDATE_AUTO){
#ifdef __ANDROID__
            /* An automatic attempt must not open Android settings or keep
             * downloading a package that the OS will refuse to install. */
            if(android(3,"","",0)){
                say("Для установки дайте разрешение Android");
                return;
            }
#endif
            start(DOWNLOAD);return;
        }
#endif
        up.phase=APPROVAL;
#ifdef __IPHONEOS__
        snprintf(up.info,sizeof(up.info),"Доступна версия %s",up.release.version);
#else
        snprintf(up.info,sizeof(up.info),"Версия %s   ·   %.1f МБ",up.release.version,up.release.size/1048576.);
#endif
        return;
    }
    /* A session may have kept a completed download waiting for hours. Verify
     * the bytes again, just before handing the package to the installer. */
    int fd=open(up.cache,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    struct stat attr;
    FILE *verified=fd>=0&&!fstat(fd,&attr)&&S_ISREG(attr.st_mode)&&attr.st_uid==getuid()&&
        attr.st_nlink==1&&attr.st_size==(off_t)up.release.size?fdopen(fd,"rb"):NULL;
    int intact=verified&&rd_package_matches(&up.release,verified);
    if(verified)fclose(verified);else if(fd>=0)close(fd);
    if(!intact){
        unlink(up.cache);up.manual=0;say("Пакет изменился. Повторите проверку");return;
    }
    FILE *f=fopen(up.receipt,"wb");
    if(f){fputs(up.release.version,f);fclose(f);}
#if defined(__ANDROID__)
    rc=android(up.manual?1:2,"",up.cache,up.release.size);
    if(!rc)say("Обновление передано Android");
#elif !defined(__IPHONEOS__)
    rc=apply_desktop(up.cache);
    if(!rc)up.phase=READY;
#else
    rc=-1;
#endif
    unlink(up.cache);
    if(rc){
        unlink(up.receipt);say("Проверьте разрешение на установку");
        if(up.manual&&rc!=-2)SDL_OpenURL(RD_RELEASE_PAGE);
    }
    up.manual=0;
}
int update_restart(void){
#if !defined(__ANDROID__) && !defined(__IPHONEOS__)
    if(up.phase==READY){
        execl(restart_path,restart_path,(char*)NULL);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING,"Remote Desktop",
            "Версия установлена. Запустите приложение ещё раз.",NULL);
        return -1;
    }
#endif
    return 0;
}
