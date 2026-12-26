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
#include "ios_pixels.h"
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
