#include "portable.h"
#if defined(__ANDROID__)
#include <jni.h>
SDL_Rect android_safe_area(int width,int height){
    JNIEnv *env=SDL_AndroidGetJNIEnv();
    jobject a=SDL_AndroidGetActivity();
    SDL_Rect empty={0};
    if(!env||!a)return empty;
    static jmethodID method;
    if(!method){
        jclass cls=(*env)->GetObjectClass(env,a);
        if(cls)method=(*env)->GetMethodID(env,cls,"safeArea","()[I");
        if(cls)(*env)->DeleteLocalRef(env,cls);
    }
    jint bounds[6]={0};
    jintArray data=method?(jintArray)(*env)->CallObjectMethod(env,a,method):NULL;
    if(data&&(*env)->GetArrayLength(env,data)==6)(*env)->GetIntArrayRegion(env,data,0,6,bounds);
    if((*env)->ExceptionCheck(env))(*env)->ExceptionClear(env);
    if(data)(*env)->DeleteLocalRef(env,data);
    (*env)->DeleteLocalRef(env,a);
    int w=bounds[0],h=bounds[1];
    if(w<=0||h<=0||(w>h&&height>width)||(w<h&&height<width))return empty;
    /* The backing buffer may have a different density from the SurfaceView.
       Round both edges inward, including during a surface resize. */
    int x=((int64_t)bounds[2]*width+w-1)/w,y=((int64_t)bounds[3]*height+h-1)/h;
    int right=(int64_t)bounds[4]*width/w,bottom=(int64_t)bounds[5]*height/h;
    return (SDL_Rect){x,y,right-x,bottom-y};
}
void system_bars(int dark){
    JNIEnv *env=SDL_AndroidGetJNIEnv();
    jobject activity=SDL_AndroidGetActivity();
    if(!env||!activity)return;
    jclass cls=(*env)->GetObjectClass(env,activity);
    jmethodID id=(*env)->GetMethodID(env,cls,"systemBars","(Z)V");
    if(id)(*env)->CallVoidMethod(env,activity,id,dark?JNI_TRUE:JNI_FALSE);
    if((*env)->ExceptionCheck(env))(*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env,cls);(*env)->DeleteLocalRef(env,activity);
}
int phone_document(int op,const char *path,const char *name,char result[256]) {
    JNIEnv *env=SDL_AndroidGetJNIEnv();
    jobject a=SDL_AndroidGetActivity();
    if(!a||!env)return -1;
    jclass cls=(*env)->GetObjectClass(env,a);
    int rc=-1;
    if(op){
        jmethodID method=(*env)->GetMethodID(env,cls,"document","(ILjava/lang/String;[B)I");
        jstring file=(*env)->NewStringUTF(env,path?path:"");
        jsize size=name?(jsize)strlen(name):0;
        jbyteArray bytes=(*env)->NewByteArray(env,size);
        if(bytes&&size)(*env)->SetByteArrayRegion(env,bytes,0,size,(const jbyte*)name);
        if(method&&file&&bytes)rc=(*env)->CallIntMethod(env,a,method,op,file,bytes);
        if(file)(*env)->DeleteLocalRef(env,file);
        if(bytes)(*env)->DeleteLocalRef(env,bytes);
    }else{
        jmethodID method=(*env)->GetMethodID(env,cls,"documentResult","()[B");
        jbyteArray b=method?(*env)->CallObjectMethod(env,a,method):NULL;
        if(!b)rc=0;
        else{
            jsize n=(*env)->GetArrayLength(env,b);
            if(n>0&&n<256){(*env)->GetByteArrayRegion(env,b,0,n,(jbyte*)result);result[n]=0;rc=1;}
            (*env)->DeleteLocalRef(env,b);
        }
    }
    if((*env)->ExceptionCheck(env)){(*env)->ExceptionClear(env);rc=-1;}
    (*env)->DeleteLocalRef(env,cls);(*env)->DeleteLocalRef(env,a);
    return rc;
}
static int projection(int action,unsigned char **rgb,int *w,int *h) {
    JNIEnv *env=SDL_AndroidGetJNIEnv();
    jobject activity=SDL_AndroidGetActivity();
    if(!env||!activity)return -1;
    jclass cls=(*env)->GetObjectClass(env,activity);
    jmethodID id=(*env)->GetMethodID(env,cls,"projection","(I)[B");
    jbyteArray arr=id?(*env)->CallObjectMethod(env,activity,id,action):NULL;
    int result=0;
    if((*env)->ExceptionCheck(env)){(*env)->ExceptionClear(env);result=-1;}
    else if(arr && !action) {
        int n=(*env)->GetArrayLength(env,arr);
        unsigned char hdr[4];
        result=-1;
        if(n>=4) {
            (*env)->GetByteArrayRegion(env,arr,0,4,(jbyte*)hdr);
            *w=hdr[0]*256+hdr[1];*h=hdr[2]*256+hdr[3];
            if(*w&&*h&&*w<=2048&&*h<=2048&&n==4+*w * *h*3 && (*rgb=malloc(n-4))) {
                (*env)->GetByteArrayRegion(env,arr,4,n-4,(jbyte*)*rgb);
                result=1;
            }
        }
    }
    if(arr)(*env)->DeleteLocalRef(env,arr);
    (*env)->DeleteLocalRef(env,cls);
    (*env)->DeleteLocalRef(env,activity);
    return result;
}
static int touch_call(int type,int x,int y) {
    JNIEnv *env=SDL_AndroidGetJNIEnv();
    jobject a=SDL_AndroidGetActivity();
    if(!a||!env)return 0;
    jclass cls=(*env)->GetObjectClass(env,a);
    int query=type==-1;
    jmethodID id=(*env)->GetMethodID(env,cls,query?"touchAvailable":"touch",query?"()Z":"(III)V");
    int available=0;
    if(id&&query)available=(*env)->CallBooleanMethod(env,a,id);
    else if(id)(*env)->CallVoidMethod(env,a,id,type,x,y);
    if((*env)->ExceptionCheck(env)){(*env)->ExceptionClear(env);available=0;}
    (*env)->DeleteLocalRef(env,cls);(*env)->DeleteLocalRef(env,a);
    return available;
}
static void activity_action(const char *method,const char *id) {
    JNIEnv *env=SDL_AndroidGetJNIEnv();
    jobject activity=SDL_AndroidGetActivity();
    if(!env||!activity)return;
    jclass cls=(*env)->GetObjectClass(env,activity);
    jmethodID mid=(*env)->GetMethodID(env,cls,method,id?"(Ljava/lang/String;)V":"()V");
    if(mid&&id) {
        jstring value=(*env)->NewStringUTF(env,id);
        (*env)->CallVoidMethod(env,activity,mid,value);
        (*env)->DeleteLocalRef(env,value);
    } else if(mid)(*env)->CallVoidMethod(env,activity,mid);
    if((*env)->ExceptionCheck(env))(*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env,cls);(*env)->DeleteLocalRef(env,activity);
}
void touch_settings(void){activity_action("configureTouch",NULL);}
void share_id(const char *id){activity_action("shareId",id);}
int touch_available(void){return touch_call(-1,0,0);}
int system_ready(int control){return (!control||touch_available())&&!projection(control?2:1,NULL,NULL,NULL);}
int system_capture(unsigned char **rgb,int *w,int *h){return projection(0,rgb,w,h);}
void system_stop(void){projection(-1,NULL,NULL,NULL);}
void system_init(void){}
void system_input(const uint32_t v[5]){
    if((v[0]==1||v[0]==2)&&v[3]==0)touch_call(v[0],v[1],v[2]);
    else if(v[0]==3&&v[4])touch_call((int32_t)v[4]>0?3:4,v[1],v[2]);
    else if((v[0]==2&&v[3]==1)||(v[0]==5&&v[1]==27))touch_call(5,0,0);
}
void system_release(void){touch_call(0,0,0);}
#elif !defined(__IPHONEOS__)
static unsigned char keys[256],buttons[3];
static void scale_size(int width,int height,int *w,int *h) {
    double scale=SDL_min(1.,SDL_min(2560./width,2560./height));
    *w=SDL_max(1,(int)(width*scale));*h=SDL_max(1,(int)(height*scale));
}
#ifdef __APPLE__
#include <ApplicationServices/ApplicationServices.h>
#include <dlfcn.h>
static CGImageRef (*snapshot)(CGDirectDisplayID);
static CGDirectDisplayID ids[RD_DISPLAY_LIMIT],current;
static uint32_t count;
int system_displays(rd_displays *s) {
    if(CGGetActiveDisplayList(RD_DISPLAY_LIMIT,ids,&count)!=kCGErrorSuccess||!count)return 0;
    current=CGMainDisplayID();
    s->count=count;s->active=1;
    for(unsigned i=0;i<count;i++) {
        s->width[i]=CGDisplayPixelsWide(ids[i]);s->height[i]=CGDisplayPixelsHigh(ids[i]);
        if(ids[i]==current)s->active=i+1;
    }
    return 1;
}
int system_select(unsigned i) {
    if(i>=count||!CGDisplayIsActive(ids[i]))return 0;
    current=ids[i];return 1;
}
void system_init(void){snapshot=dlsym(RTLD_DEFAULT,"CGDisplayCreateImage");}
int system_has_control(void){return AXIsProcessTrusted();}
int system_ready(int control) {
    if(!snapshot||(!CGPreflightScreenCaptureAccess()&&!CGRequestScreenCaptureAccess()))return 0;
    if(!control||AXIsProcessTrusted())return 1;
    const void *prompt=kAXTrustedCheckOptionPrompt,*yes=kCFBooleanTrue;
    CFDictionaryRef opts=CFDictionaryCreate(NULL,&prompt,&yes,1,NULL,NULL);
    AXIsProcessTrustedWithOptions(opts);CFRelease(opts);
    return 0;
}
int system_capture(unsigned char **rgb,int *w,int *h) {
    CGImageRef im=snapshot(current?current:CGMainDisplayID());
    if(!im)return -1;
    scale_size(CGImageGetWidth(im),CGImageGetHeight(im),w,h);
    CGColorSpaceRef cs=CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx=CGBitmapContextCreate(NULL,*w,*h,8,*w*4,cs,kCGImageAlphaNoneSkipLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if(!ctx){CGImageRelease(im);return -1;}
    CGContextSetInterpolationQuality(ctx,kCGInterpolationHigh);
    CGContextDrawImage(ctx,CGRectMake(0,0,*w,*h),im);CGImageRelease(im);
    unsigned char *p=CGBitmapContextGetData(ctx);
    *rgb=malloc(*w * *h * 3);
    if(*rgb)for(int i=0;i<*w * *h;i++)memcpy(*rgb+i*3,p+i*4,3);
    CGContextRelease(ctx);
    return *rgb?1:-1;
}
static void post(CGEventRef e){if(e){CGEventPost(kCGHIDEventTap,e);CFRelease(e);}}
static void key(int vk,int down) {
    static const int letters[]={0,11,8,2,14,3,5,4,34,38,40,37,46,45,31,35,12,15,1,17,32,9,13,7,16,6};
    static const int digits[]={29,18,19,20,21,23,22,26,28,25};
    static const int other[256]={[8]=51,[9]=48,[13]=36,[16]=56,[17]=59,[18]=58,[27]=53,[32]=49,
       [37]=123,[38]=126,[39]=124,[40]=125,[46]=117,[91]=55};
    int code=vk>='A'&&vk<='Z'?letters[vk-'A']:vk>='0'&&vk<='9'?digits[vk-'0']:other[vk];
    if(code||vk=='A')post(CGEventCreateKeyboardEvent(NULL,(CGKeyCode)code,down));
}
static CGPoint point;
static void pointer(int type,int b,int x,int y,int wheel) {
    if(x>=0) {
        CGRect r=CGDisplayBounds(current?current:CGMainDisplayID());
        point=CGPointMake(r.origin.x+x*(r.size.width-1)/65535.,r.origin.y+y*(r.size.height-1)/65535.);
    }
    if(type==3){post(CGEventCreateScrollWheelEvent(NULL,kCGScrollEventUnitLine,1,wheel>0?1:-1));return;}
    static const CGEventType kinds[][3]={
        {kCGEventLeftMouseDragged,kCGEventRightMouseDragged,kCGEventOtherMouseDragged},
        {kCGEventLeftMouseDown,kCGEventRightMouseDown,kCGEventOtherMouseDown},
        {kCGEventLeftMouseUp,kCGEventRightMouseUp,kCGEventOtherMouseUp}};
    if(!type)b=buttons[0]?0:buttons[1]?1:2;
    post(CGEventCreateMouseEvent(NULL,!type&&!buttons[b]?kCGEventMouseMoved:kinds[type][b],point,b));
}
static void finish(void){}
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
static Display *display;
static int screen;
static SDL_Rect outputs[RD_DISPLAY_LIMIT],selected;
static int count;
static int valid_rect(SDL_Rect r) {
    return r.x>=0&&r.y>=0&&r.w>0&&r.h>0&&r.x+r.w<=DisplayWidth(display,screen)&&
        r.y+r.h<=DisplayHeight(display,screen);
}
int system_displays(rd_displays *s) {
    count=0;
    int total=SDL_GetNumVideoDisplays();
    for(int i=0;i<total&&count<RD_DISPLAY_LIMIT;i++){
        SDL_Rect r;
        if(SDL_GetDisplayBounds(i,&r)||!valid_rect(r))continue;
        outputs[count]=r;s->width[count]=r.w;s->height[count]=r.h;
        count++;
    }
    if(!count)return 0;
    s->count=count;s->active=1;selected=outputs[0];return 1;
}
int system_select(unsigned i) {
    if(i>=(unsigned)count||!valid_rect(outputs[i]))return 0;
    selected=outputs[i];return 1;
}
void system_init(void){XInitThreads();}
int system_has_control(void) {
    int a,b,c,d;
    return display&&XTestQueryExtension(display,&a,&b,&c,&d);
}
int system_ready(int control) {
    if(!getenv("DISPLAY")||getenv("WAYLAND_DISPLAY"))return 0;
    display=XOpenDisplay(NULL);
    if(!display)return 0;
    screen=DefaultScreen(display);
    selected=(SDL_Rect){0,0,DisplayWidth(display,screen),DisplayHeight(display,screen)};
    return !control||system_has_control();
}
static unsigned char channel(unsigned long pixel,unsigned long mask) {
    if(!mask)return 0;
    unsigned long low=mask&-mask;
    return ((pixel&mask)/low)*255/(mask/low);
}
int system_capture(unsigned char **rgb,int *w,int *h) {
    if(!valid_rect(selected))return -1;
    int width=selected.w,height=selected.h;
    XImage *im=XGetImage(display,RootWindow(display,screen),selected.x,selected.y,width,height,AllPlanes,ZPixmap);
    if(!im)return -1;
    scale_size(width,height,w,h);
    unsigned char *out=*rgb=malloc(*w * *h * 3);
    if(out)for(int y=0;y<*h;y++)for(int x=0;x<*w;x++){
        int x0=x*width/ *w,y0=y*height/ *h;
        if(width==*w&&height==*h){
            unsigned long p=XGetPixel(im,x0,y0);
            *out++=channel(p,im->red_mask);*out++=channel(p,im->green_mask);*out++=channel(p,im->blue_mask);
        }else{
            int x1=(x+1)*width/ *w,y1=(y+1)*height/ *h;
            unsigned r=0,g=0,b=0,n=0;
            for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++) {
                unsigned long p=XGetPixel(im,i,j);
                r+=channel(p,im->red_mask);g+=channel(p,im->green_mask);b+=channel(p,im->blue_mask);n++;
            }
            *out++=r/n;*out++=g/n;*out++=b/n;
        }
    }
    XDestroyImage(im);
    return *rgb?1:-1;
}
static void key(int vk,int down) {
    static const KeySym codes[256]={[8]=XK_BackSpace,[9]=XK_Tab,[13]=XK_Return,[16]=XK_Shift_L,
        [17]=XK_Control_L,[18]=XK_Alt_L,[27]=XK_Escape,[32]=XK_space,[37]=XK_Left,[38]=XK_Up,
        [39]=XK_Right,[40]=XK_Down,[46]=XK_Delete,[91]=XK_Super_L};
    KeySym sym=vk>='A'&&vk<='Z'?vk+32:vk>='0'&&vk<='9'?vk:codes[vk];
    KeyCode code=sym?XKeysymToKeycode(display,sym):0;
    if(code)XTestFakeKeyEvent(display,code,down,0);
    XFlush(display);
}
static void pointer(int type,int b,int x,int y,int wheel) {
    static const int ids[]={1,3,2};
    if(x>=0)XTestFakeMotionEvent(display,screen,selected.x+(int)((int64_t)x*(selected.w-1)/65535),
                                  selected.y+(int)((int64_t)y*(selected.h-1)/65535),0);
    if(type==1||type==2)XTestFakeButtonEvent(display,ids[b],type==1,0);
    if(type==3)for(int i=1;i>=0;i--)XTestFakeButtonEvent(display,wheel>0?4:5,i,0);
    XFlush(display);
}
static void finish(void){if(display)XCloseDisplay(display);display=NULL;}
#endif
void system_input(const uint32_t v[5]) {
    if(v[0]>=4&&v[0]<=5&&v[1]<256) {
        if(v[0]==4||keys[v[1]])key(v[1],keys[v[1]]=v[0]==4);
    } else if(v[0]<4&&v[3]<3) {
        if(v[0]==2&&!buttons[v[3]])return;
        if(v[0]==1||v[0]==2)buttons[v[3]]=v[0]==1;
        pointer(v[0],v[3],v[1],v[2],(int32_t)v[4]);
    }
}
void system_release(void) {
    for(int i=0;i<256;i++)if(keys[i])key(i,keys[i]=0);
    for(int i=0;i<3;i++)if(buttons[i]){pointer(2,i,-1,-1,0);buttons[i]=0;}
}
void system_stop(void){system_release();finish();}
#endif
