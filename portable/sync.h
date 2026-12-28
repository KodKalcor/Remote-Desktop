/* SDL owns the live book. Network operations only see private snapshots. */
#include "webdav.h"
#include <mbedtls/platform_util.h>
static rd_dav current_dav,draft_dav;
static int remember_dav,has_vault,history_page;
static char sync_message[192];
static SDL_Thread *sync_thread;
static SDL_atomic_t sync_done;
static Uint64 sync_due;
static int sync_manual;
#ifndef RD_PHONE_TEST
static struct {
    rd_catalog data;
    rd_dav config;
    int result;
} work;
static int sync_run(void *unused){
    (void)unused;
    work.result=rd_sync_run(&work.config,&work.data,dav_exchange,NULL);
    SDL_AtomicSet(&sync_done,1);return 0;
}
static void sync_init(void){
    char path[2048];
    if(profile_path(path,"webdav.enabled")||access(path,F_OK))return;
    has_vault=1;
    if(dav_vault(VAULT_READ,&current_dav)||!rd_dav_valid(&current_dav)){
        mbedtls_platform_zeroize(&current_dav,sizeof(current_dav));
        strcpy(sync_message,"Не удалось открыть хранилище паролей");
    }else{
        sync_due=SDL_GetTicks64()+14000;
        remember_dav=1;
    }
}
static void sync_start(int manual){
    if(sync_thread)return;
    const rd_dav *settings=*current_dav.user?&current_dav:&draft_dav;
    if(!rd_dav_valid(settings)||catalog_blocked){
        strcpy(sync_message,rd_sync_status(catalog_blocked?RD_SYNC_LOCAL:RD_SYNC_CONFIG));return;
    }
    work.config=*settings;work.data=catalog;
    SDL_AtomicSet(&sync_done,0);
    sync_manual=manual;
    sync_due=SDL_GetTicks64()+900000;
    sync_thread=SDL_CreateThread(sync_run,"WebDAV",NULL);
    if(!sync_thread){
        mbedtls_platform_zeroize(&work,sizeof(work));
        strcpy(sync_message,rd_sync_status(RD_SYNC_LOCAL));
    }else strcpy(sync_message,"Обмен с WebDAV…");
}
static int sync_save(void){
    if(dav_vault(VAULT_SAVE,&current_dav))return -1;
    if(save_private("webdav.enabled","1",1)){
        dav_vault(VAULT_DELETE,&current_dav);return -1;
    }
    has_vault=1;return 0;
}
static void sync_unlink(void){
    char path[2048];
    if(sync_thread)return;
    if(has_vault&&(dav_vault(VAULT_DELETE,&current_dav)||
       profile_path(path,"webdav.enabled")||(unlink(path)&&errno!=ENOENT))){
        strcpy(sync_message,"Не удалось удалить сохранённый профиль");return;
    }
    mbedtls_platform_zeroize(&current_dav,sizeof(current_dav));
    mbedtls_platform_zeroize(&draft_dav,sizeof(draft_dav));
    has_vault=remember_dav=0;
    strcpy(sync_message,"Отключено. Адресная книга осталась здесь");
}
static void sync_poll(int idle){
    if(!sync_thread){
        if(idle&&current_dav.automatic&&SDL_GetTicks64()>=sync_due)sync_start(0);
        return;
    }
    if(!SDL_AtomicGet(&sync_done)||pane==5)return;
    SDL_WaitThread(sync_thread,NULL);sync_thread=NULL;
    int result=work.result;
    if(!result){
        if(rd_catalog_merge(&work.data,&catalog))result=RD_SYNC_LIMIT;
        else if(store_catalog(&work.data))result=RD_SYNC_LOCAL;
        else{
            Options o={0};options(&o);
            catalog=work.data;rebuild(&o);library(1);
            page=history_page=0;
        }
    }
    strcpy(sync_message,rd_sync_status(result));
    if(!result&&sync_manual&&!*current_dav.user){
        current_dav=work.config;
        if(remember_dav&&sync_save()){
            remember_dav=0;
            strcpy(sync_message,"Готово. Пароль доступен до выхода");
        }
        mbedtls_platform_zeroize(&draft_dav,sizeof(draft_dav));
    }
    mbedtls_platform_zeroize(&work,sizeof(work));
}
static void sync_shutdown(void){
    if(sync_thread){
        SDL_WaitThread(sync_thread,NULL);
        mbedtls_platform_zeroize(&work,sizeof(work));
    }
    mbedtls_platform_zeroize(&current_dav,sizeof(current_dav));
    mbedtls_platform_zeroize(&draft_dav,sizeof(draft_dav));
}
#endif
