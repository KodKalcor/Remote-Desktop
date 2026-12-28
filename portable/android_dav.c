#include "portable.h"
#include "webdav.h"
#include <jni.h>
#include <mbedtls/platform_util.h>

static jbyteArray octets(JNIEnv *e,const void *bytes,size_t n){
    jbyteArray array=(*e)->NewByteArray(e,(jsize)n);
    if(bytes&&array)(*e)->SetByteArrayRegion(e,array,0,(jsize)n,bytes);
    return array;
}
int dav_vault(int op,rd_dav *a){
    JNIEnv *e=SDL_AndroidGetJNIEnv();
    if(!e||(*e)->PushLocalFrame(e,8)<0)return -1;
    jobject activity=SDL_AndroidGetActivity();
    int status=-1;
    if(activity){
        jclass c=(*e)->GetObjectClass(e,activity);
        jmethodID m=(*e)->GetMethodID(e,c,"webDavCredentials","(I[B)I");
        if(m){
            jbyteArray profile=octets(e,op==VAULT_SAVE?a:NULL,sizeof(*a));
            if(profile){
                status=(*e)->CallIntMethod(e,activity,m,op,profile);
                if(!(*e)->ExceptionCheck(e)){
                    if(op==VAULT_READ&&!status)(*e)->GetByteArrayRegion(e,profile,0,sizeof(*a),(jbyte *)a);
                    const rd_dav empty={0};
                    (*e)->SetByteArrayRegion(e,profile,0,sizeof(*a),(const jbyte *)&empty);
                }
            }
        }
    }
    if((*e)->ExceptionCheck(e)){(*e)->ExceptionClear(e);status=-1;}
    (*e)->PopLocalFrame(e,NULL);
    return status;
}
int dav_exchange(void *ctx,const rd_dav *a,const char *url,const char *upload,size_t length,
                 char *bytes,size_t *received,char etag[192]){
    (void)ctx;
    JNIEnv *e=SDL_AndroidGetJNIEnv();
    if(!e||(*e)->PushLocalFrame(e,12)<0)return 0;
    jobject activity=SDL_AndroidGetActivity();
    int status=0;
    char basic[640];
    if(!activity||rd_dav_basic(a,basic))goto done;
    jclass c=(*e)->GetObjectClass(e,activity);
    jmethodID m=(*e)->GetMethodID(e,c,"webDavTransfer","([B[B[B[B[B[I)I");
    if(!m)goto done;
    jbyteArray endpoint=octets(e,url,strlen(url));
    if(!endpoint)goto done;
    jbyteArray auth=octets(e,basic,strlen(basic));
    if(!auth)goto done;
    jbyteArray payload=upload?octets(e,upload,length):NULL;
    if(upload&&!payload)goto done;
    jbyteArray tag=octets(e,etag,192);
    if(!tag)goto done;
    jbyteArray response=octets(e,NULL,upload?0:RD_DAV_LIMIT);
    if(!response)goto done;
    jintArray size=(*e)->NewIntArray(e,1);
    if(!size)goto done;
    status=(*e)->CallIntMethod(e,activity,m,endpoint,auth,payload,tag,response,size);
    if(!(*e)->ExceptionCheck(e)&&!upload&&status==200){
        jint n=0;
        (*e)->GetIntArrayRegion(e,size,0,1,&n);
        if(n<0||n>RD_DAV_LIMIT){status=413;goto done;}
        *received=(size_t)n;
        (*e)->GetByteArrayRegion(e,response,0,n,(jbyte *)bytes);
        (*e)->GetByteArrayRegion(e,tag,0,191,(jbyte *)etag);
        etag[191]=0;
    }
done:
    mbedtls_platform_zeroize(basic,sizeof(basic));
    if((*e)->ExceptionCheck(e)){(*e)->ExceptionClear(e);status=0;}
    (*e)->PopLocalFrame(e,NULL);return status;
}
