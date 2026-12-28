#import <Foundation/Foundation.h>
#import <TargetConditionals.h>
#if TARGET_OS_IOS
/* Unsigned development builds on iOS can announce a release, not replace
 * the app. No package is downloaded by this code path. */
int ios_channel(const char *url,const char *path,unsigned limit) {
    @autoreleasepool {
        NSURL *source=[NSURL URLWithString:[NSString stringWithUTF8String:url]];
        NSMutableURLRequest *request=[NSMutableURLRequest requestWithURL:source cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:20];
        [request setValue:[NSString stringWithFormat:@"bytes=0-%u",limit] forHTTPHeaderField:@"Range"];
        dispatch_semaphore_t done=dispatch_semaphore_create(0);
        __block NSData *data=nil;
        NSURLSessionDataTask *task=[NSURLSession.sharedSession dataTaskWithRequest:request completionHandler:^(NSData *response,NSURLResponse *r,NSError *error) {
            if(!error&&[r.URL.scheme isEqualToString:@"https"]&&response.length&&response.length<=limit)data=response;
            dispatch_semaphore_signal(done);
        }];
        [task resume];
        if(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,25*NSEC_PER_SEC))){[task cancel];return -1;}
        return data&&[data writeToFile:[NSString stringWithUTF8String:path] atomically:YES]?0:-1;
    }
}
#else
void rd_cleanup_bundle(const char *path) {
    @autoreleasepool {
        NSString *s=[NSString stringWithUTF8String:path];
        if([s.lastPathComponent isEqualToString:@"RemoteDesktop.app"]&&[s.stringByDeletingLastPathComponent.lastPathComponent hasPrefix:@".rd-update-"])
            [[NSFileManager defaultManager] removeItemAtPath:s error:nil];
    }
}
#endif
