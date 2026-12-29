#import <Foundation/Foundation.h>
#include "portable.h"
#include "ios_group.h"

/* The app and its ReplayKit extension need the same derived key. Keep it
 * out of the invitation and of the files used to signal pending requests. */
static NSURL *keyURL(const char *deviceID) {
    if(strlen(deviceID)!=9||strspn(deviceID,"0123456789")!=9)return nil;
    NSURL *shared=groupFile([NSString stringWithFormat:@"access-%s.v1",deviceID]);
#ifndef RD_BROADCAST
    char *dir=SDL_GetPrefPath("KodKalcor","RemoteDesktop");
    if(!dir)return nil;
    NSURL *old=[[NSURL fileURLWithPath:[NSString stringWithUTF8String:dir] isDirectory:YES]
        URLByAppendingPathComponent:@"access.v1"];
    SDL_free(dir);
    if(!shared)return old; /* unsigned / foreground-only build */
    NSFileManager *fm=NSFileManager.defaultManager;
    if([fm fileExistsAtPath:old.path]){
        if([fm fileExistsAtPath:shared.path]||
           ![fm setAttributes:@{NSFileProtectionKey:NSFileProtectionComplete} ofItemAtPath:old.path error:nil]||
           ![fm moveItemAtURL:old toURL:shared error:nil])return nil;
    }
#endif
    return shared;
}

int rd_ios_load_key(const char *deviceID,unsigned char key[16]) {
    @autoreleasepool {
        NSURL *url=keyURL(deviceID);
        if(!url)return 0;
        NSData *bytes=[NSData dataWithContentsOfURL:url];
        if(bytes.length!=16)return 0;
        [bytes getBytes:key length:16];
        return 1;
    }
}
#ifndef RD_BROADCAST
int rd_ios_save_key(const char *deviceID,unsigned char *key) {
    @autoreleasepool {
        NSURL *url=keyURL(deviceID);
        if(!url)return -1;
        if(!key)return [NSFileManager.defaultManager removeItemAtURL:url error:nil]?0:-1;
        NSData *data=[NSData dataWithBytesNoCopy:key length:16 freeWhenDone:NO];
        return [data writeToURL:url options:NSDataWritingAtomic|NSDataWritingFileProtectionComplete error:nil]?0:-1;
    }
}
void rd_ios_prepare_key(const char *deviceID) {
    @autoreleasepool { (void)keyURL(deviceID); }
}
#endif
