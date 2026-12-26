#import <ReplayKit/ReplayKit.h>
#import <CoreVideo/CoreVideo.h>
#import <CoreMedia/CoreMedia.h>
#include "portable.h"
/* The iOS recorder is scoped to the foreground app. Never capture audio. */
static NSData *latest;
static NSInteger generation;
static int width,height;
static BOOL requested;
void system_init(void){}
void system_input(const uint32_t v[5]){(void)v;}
void system_release(void){}
void system_stop(void) {
    RPScreenRecorder *rec=RPScreenRecorder.sharedRecorder;
    @synchronized(rec){generation++;requested=NO;latest=nil;}
    if(rec.recording)[rec stopCaptureWithHandler:^(NSError *error){}];
}
static NSData *rgb_frame(CVPixelBufferRef pix,int *w,int *h) {
    if(!pix||CVPixelBufferLockBaseAddress(pix,kCVPixelBufferLock_ReadOnly))return nil;
    int sw=(int)CVPixelBufferGetWidth(pix),sh=(int)CVPixelBufferGetHeight(pix);
    int step=MAX(1,(MAX(sw,sh)+1599)/1600);
    *w=sw/step;*h=sh/step;
    NSMutableData *buf=[NSMutableData dataWithLength:*w * *h * 3];
    uint8_t *d=buf.mutableBytes;
    OSType fmt=CVPixelBufferGetPixelFormatType(pix);
    if(fmt==kCVPixelFormatType_32BGRA){
        uint8_t *src=CVPixelBufferGetBaseAddress(pix);
        size_t pitch=CVPixelBufferGetBytesPerRow(pix);
        for(int y=0;y<*h;y++)for(int x=0;x<*w;x++){
            uint8_t *p=src+y*step*pitch+x*step*4;
            *d++=p[2];*d++=p[1];*d++=p[0];
        }
    } else if(CVPixelBufferGetPlaneCount(pix)==2) {
        uint8_t *a=CVPixelBufferGetBaseAddressOfPlane(pix,0),*b=CVPixelBufferGetBaseAddressOfPlane(pix,1);
        size_t sy=CVPixelBufferGetBytesPerRowOfPlane(pix,0),sc=CVPixelBufferGetBytesPerRowOfPlane(pix,1);
        for(int y=0;y<*h;y++)for(int x=0;x<*w;x++){
            int i=y*step,j=x*step,l=a[i*sy+j];
            uint8_t *uv=b+(i/2)*sc+(j&~1);
            int u=uv[0]-128,v=uv[1]-128;
            *d++=SDL_clamp(l+359*v/256,0,255);*d++=SDL_clamp(l-(88*u+183*v)/256,0,255);
            *d++=SDL_clamp(l+454*u/256,0,255);
        }
    } else buf=nil;
    CVPixelBufferUnlockBaseAddress(pix,kCVPixelBufferLock_ReadOnly);
    return buf;
}
int system_ready(int control) {
    RPScreenRecorder *rec=RPScreenRecorder.sharedRecorder;
    if(control||!rec.available||rec.recording)return 0;
    rec.microphoneEnabled=NO;
    NSInteger ticket=++generation;
    requested=YES;
    [rec startCaptureWithHandler:^(CMSampleBufferRef sample,RPSampleBufferType type,NSError *error){
        if(error){@synchronized(rec){if(generation==ticket)requested=NO;}return;}
        if(type!=RPSampleBufferTypeVideo||!sample)return;
        @synchronized(rec){if(ticket!=generation||latest||!requested)return;}
        int w,h;
        NSData *data=rgb_frame(CMSampleBufferGetImageBuffer(sample),&w,&h);
        @synchronized(rec){if(generation==ticket&&data){latest=data;width=w;height=h;}}
    } completionHandler:^(NSError *error){
        @synchronized(rec){
            if(generation==ticket)requested=!error;
            else if(!error&&!requested)[rec stopCaptureWithHandler:^(NSError *ignored){}];
        }
    }];
    return 1;
}
int system_capture(unsigned char **rgb,int *w,int *h) {
    @synchronized(RPScreenRecorder.sharedRecorder) {
        if(!requested)return -1;
        if(!latest)return 0;
        *w=width;*h=height;
        *rgb=malloc(latest.length);
        if(*rgb)memcpy(*rgb,latest.bytes,latest.length);
        latest=nil;return *rgb?1:-1;
    }
}
