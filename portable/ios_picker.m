#import <UIKit/UIKit.h>
#import <ReplayKit/ReplayKit.h>
#include <math.h>
#include "portable.h"
#include "ios_group.h"
#include <SDL_syswm.h>

static NSString *ticket,*request;
static RPSystemBroadcastPickerView *picker;
static Uint32 lastCheck;

/* UIKit reports points for the current view, SDL renders into backing pixels.
 * The view can move to another display or change shape while sharing. */
SDL_Rect ios_safe_area(SDL_Window *handle,int width,int height,int dark){
    SDL_Rect all={0,0,width,height};
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if(!SDL_GetWindowWMInfo(handle,&info))return all;
    UIWindow *window=info.info.uikit.window;
    UIView *view=window.rootViewController.view;
    CGSize size=view.bounds.size;
    if(size.width<=0||size.height<=0)return all;
    UIUserInterfaceStyle style=dark?UIUserInterfaceStyleDark:UIUserInterfaceStyleLight;
    if(window.overrideUserInterfaceStyle!=style)window.overrideUserInterfaceStyle=style;
    UIEdgeInsets insets=view.safeAreaInsets;
    int left=(int)ceil(insets.left*width/size.width);
    int right=(int)ceil(insets.right*width/size.width);
    int top=(int)ceil(insets.top*height/size.height);
    int bottom=(int)ceil(insets.bottom*height/size.height);
    if(left+right>=width||top+bottom>=height)return all;
    return (SDL_Rect){left,top,width-left-right,height-top-bottom};
}

void broadcast_stop(void) {
    [picker removeFromSuperview];picker=nil;
    if(ticket && [getValue(@"session") isEqualToString:ticket]) {
        erase(@"session");erase(@"grant");erase(@"credentials");erase(@"comparison");erase(@"incoming");erase(@"ready");erase(@"passwordLogin");
    }
    ticket=request=nil;
}

int broadcast_start(App *app) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if(!SDL_GetWindowWMInfo(app->window,&info)||!groupFile(@"session"))return 0;
    UIWindow *window=info.info.uikit.window;
    if(!window)return 0;
    rd_ios_prepare_key(app->id);
    ticket=[NSUUID UUID].UUIDString;
    request=nil;
    erase(@"incoming");erase(@"passwordLogin");erase(@"comparison");erase(@"grant");erase(@"ready");
    NSString *data=[NSString stringWithFormat:@"%@,%s,%s,%.0f",ticket,app->id,app->pass,
        [NSDate date].timeIntervalSince1970];
    if(!put(@"session",ticket)||!put(@"credentials",data)) {broadcast_stop();return 0;}
    CGFloat w=window.bounds.size.width,h=window.bounds.size.height;
    picker=[[RPSystemBroadcastPickerView alloc] initWithFrame:CGRectMake(w/2-27,h/2-2,54,54)];
    picker.preferredExtension=@"dev.kodkalcor.remote.broadcast";
    picker.showsMicrophoneButton=NO;
    picker.backgroundColor=UIColor.systemGray5Color;
    picker.layer.cornerRadius=12;
    picker.autoresizingMask=UIViewAutoresizingFlexibleTopMargin|UIViewAutoresizingFlexibleBottomMargin|
        UIViewAutoresizingFlexibleLeftMargin|UIViewAutoresizingFlexibleRightMargin;
    [window addSubview:picker];
    lastCheck=0;
    return 1;
}
int broadcast_tick(App *app) {
    Uint32 now=SDL_GetTicks();
    if(now-lastCheck<150)return 1;
    lastCheck=now;
    if(!ticket||![getValue(@"session") isEqualToString:ticket])return 0;
    NSString *incoming=getValue(@"incoming");
    if(app->state==APPROVE&&![request isEqualToString:incoming]){
        app->state=DIAL;
        app->redial=1;app->comparison[0]=0;app->password_login=0;
        strcpy(app->status,"Ожидание входа по паролю");
        request=nil;
    }
    if(app->state==DIAL) {
        if(now-app->started>=300000)return 0;
        if([getValue(@"ready") isEqualToString:ticket]){
            [picker removeFromSuperview];picker=nil;
            strcpy(app->status,"Передайте ID собеседнику");
        }
        if([incoming hasPrefix:[ticket stringByAppendingString:@"/"]]) {
            [picker removeFromSuperview];picker=nil;
            memset(app->pass,0,sizeof(app->pass));
            NSString *comparison=getValue(@"comparison");
            if(!comparison||![comparison getCString:app->comparison maxLength:sizeof(app->comparison) encoding:NSASCIIStringEncoding])return 0;
            request=incoming;
            app->password_login=[getValue(@"passwordLogin") isEqualToString:request];
            app->state=APPROVE;
            strcpy(app->status,"Принимайте только ожидаемые запросы");
        }
    }
    return 1;
}
int broadcast_allow(void) {
    return ticket && request && [getValue(@"incoming") isEqualToString:request] &&
        [getValue(@"session") isEqualToString:ticket] && put(@"grant",request);
}
