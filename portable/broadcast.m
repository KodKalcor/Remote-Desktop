#import <ReplayKit/ReplayKit.h>
#import <CoreMedia/CoreMedia.h>
#include "portable.h"
#include "ios_group.h"
#include "ios_pixels.h"
#include <signal.h>
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

/* Process the connection on a serial queue. Only the extension owns the socket.
   The containing app must approve this particular encrypted connection. */
int rd_receive(App *a,int type,const unsigned char *p,unsigned n) {
    if(type==RD_MSG_DISCONNECT||a->state!=ACTIVE)return -1;
    if(type==RD_MSG_PING && n==8)return rd_send(a,RD_MSG_PONG,p,n);
    if(type==RD_MSG_ACK&&n==4){
        uint32_t seq;memcpy(&seq,p,4);
        if(ntohl(seq)-a->ack==1 && a->ack!=a->seq)a->ack++;
    }
    if(type==RD_MSG_SELECT_DISPLAY){unsigned char v=0;return rd_send(a,RD_MSG_DISPLAY_CHANGED,&v,1);}
    return 0;
}
static void append_jpeg(void *ctx,void *buf,int n) {
    NSMutableData *data=(__bridge NSMutableData *)ctx;
    [data appendBytes:buf length:n];
}
@interface ScreenBroadcast : RPBroadcastSampleHandler
@end
@implementation ScreenBroadcast {
    App peer;
    NSString *nonce,*request;
    dispatch_queue_t network;
    dispatch_source_t tick;
    dispatch_semaphore_t slot;
    BOOL closed,announced,registered;
    atomic_bool enabled,paused;
}

- (void)shutdown:(BOOL)notify {
    if(closed)return;
    closed=YES;atomic_store(&enabled,false);
    if(tick){dispatch_source_cancel(tick);tick=nil;}
    if(nonce && [getValue(@"session") isEqualToString:nonce]){
        erase(@"session");erase(@"credentials");erase(@"grant");erase(@"comparison");erase(@"incoming");erase(@"ready");erase(@"passwordLogin");
    }
    rd_end(&peer);
    memset(&peer,0,sizeof(peer));
    if(notify)[self finishBroadcastWithError:[NSError errorWithDomain:@"dev.kodkalcor.remote"
        code:1 userInfo:@{NSLocalizedDescriptionKey:@"Remote Desktop sharing ended."}]];
}

- (void)pollConnection {
    if(closed)return;
    if(![getValue(@"session") isEqualToString:nonce]||rd_poll(&peer)){[self shutdown:YES];return;}
    if(peer.state==DIAL&&announced) {
        erase(@"incoming");erase(@"grant");erase(@"comparison");erase(@"passwordLogin");
        request=nil;announced=NO;
    }
    if(peer.state==DIAL && !registered && peer.registered)registered=put(@"ready",nonce);
    if(peer.state==APPROVE) {
        if(!announced&&(*peer.comparison||peer.password_login)) {
            request=[NSString stringWithFormat:@"%@/%@",nonce,[NSUUID UUID].UUIDString];
            announced=put(@"comparison",[NSString stringWithUTF8String:peer.comparison]) &&
                (!peer.password_login||put(@"passwordLogin",request)) && put(@"incoming",request);
        }
        if(announced && [getValue(@"grant") isEqualToString:request]) {
            erase(@"grant");
            memset(peer.pass,0,sizeof(peer.pass));
            peer.state=ACTIVE;peer.access=1;peer.last=SDL_GetTicks();
            unsigned char mode=1;
            if(rd_send(&peer,RD_MSG_ACCESS,&mode,1)){[self shutdown:YES];return;}
            atomic_store(&enabled,true);
        }
    }
}

- (void)broadcastStartedWithSetupInfo:(NSDictionary<NSString *,NSObject *> *)setupInfo {
    signal(SIGPIPE,SIG_IGN);
    network=dispatch_queue_create("dev.kodkalcor.remote.screen",DISPATCH_QUEUE_SERIAL);
    slot=dispatch_semaphore_create(1);
    NSArray<NSString *> *parts=[getValue(@"credentials") componentsSeparatedByString:@","];
    erase(@"credentials");
    nonce=getValue(@"session");
    double age=parts.count==4?[NSDate date].timeIntervalSince1970-parts[3].doubleValue:301;
    if(parts.count!=4 || age< -1 || age>300 || ![parts[0] isEqualToString:nonce] ||
       ![parts[1] getCString:peer.id maxLength:sizeof(peer.id) encoding:NSASCIIStringEncoding] ||
       ![parts[2] getCString:peer.pass maxLength:sizeof(peer.pass) encoding:NSASCIIStringEncoding]) {
        [self shutdown:YES];return;
    }
    peer.hosting=1;
    if(rd_open(&peer)){[self shutdown:YES];return;}
    tick=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,network);
    dispatch_source_set_timer(tick,DISPATCH_TIME_NOW,40*NSEC_PER_MSEC,5*NSEC_PER_MSEC);
    __weak ScreenBroadcast *weakSelf=self;
    dispatch_source_set_event_handler(tick,^{@autoreleasepool{[weakSelf pollConnection];}});
    dispatch_resume(tick);
}
- (void)broadcastPaused{atomic_store(&paused,true);}
- (void)broadcastResumed{atomic_store(&paused,false);}
- (void)broadcastFinished {
    atomic_store(&enabled,false);
    if(network)dispatch_sync(network,^{[self shutdown:NO];});
}
- (void)sendScreen:(CMSampleBufferRef)sample {
    if(closed||!atomic_load(&enabled)||atomic_load(&paused)||peer.seq-peer.ack>=2||
       SDL_GetTicks()-peer.last_frame<80||![getValue(@"session") isEqualToString:nonce])return;
    peer.last_frame=SDL_GetTicks();
    int w,h;
    NSData *rgb=rgb_frame(CMSampleBufferGetImageBuffer(sample),&w,&h);
    if(!rgb||w<=0||h<=0)return;
    NSMutableData *data=[NSMutableData dataWithLength:RD_FRAME_WIRE_HEADER_SIZE];
    if(!stbi_write_jpg_to_func(append_jpeg,(__bridge void*)data,w,h,3,rgb.bytes,70))return;
    if(data.length<=RD_FRAME_WIRE_HEADER_SIZE||data.length>RD_MAX_PAYLOAD)return;
    rd_frame_wire_pack(data.mutableBytes,w,h,w*4,0,RD_FRAME_FLAG_JPEG,++peer.seq,
        (uint64_t)peer.last_frame*1000,(uint32_t)data.length-RD_FRAME_WIRE_HEADER_SIZE);
    if(rd_send(&peer,RD_MSG_SCREEN_FRAME,data.bytes,(unsigned)data.length))[self shutdown:YES];
}
- (void)processSampleBuffer:(CMSampleBufferRef)sample withType:(RPSampleBufferType)type {
    if(type!=RPSampleBufferTypeVideo||!sample||!atomic_load(&enabled)||atomic_load(&paused)||
       dispatch_semaphore_wait(slot,DISPATCH_TIME_NOW))return;
    CFRetain(sample);
    dispatch_async(network,^{
        @autoreleasepool{[self sendScreen:sample];}
        CFRelease(sample);
        dispatch_semaphore_signal(self->slot);
    });
}
@end
