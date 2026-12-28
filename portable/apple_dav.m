#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include "webdav.h"
#include <mbedtls/platform_util.h>

int dav_vault(int operation,rd_dav *account){
    @autoreleasepool {
        NSDictionary *query=@{(__bridge id)kSecClass:(__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService:@"dev.kodkalcor.remote.webdav",
            (__bridge id)kSecAttrAccount:@"primary"};
        if(operation==VAULT_DELETE){
            OSStatus status=SecItemDelete((__bridge CFDictionaryRef)query);
            return status==errSecSuccess||status==errSecItemNotFound?0:-1;
        }
        NSMutableDictionary *item=[query mutableCopy];
        if(operation==VAULT_SAVE){
            NSDictionary *attributes=@{(__bridge id)kSecValueData:[NSData dataWithBytes:account length:sizeof(*account)],
                (__bridge id)kSecAttrAccessible:(__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly};
            OSStatus status=SecItemUpdate((__bridge CFDictionaryRef)query,(__bridge CFDictionaryRef)attributes);
            if(status==errSecItemNotFound){
                [item addEntriesFromDictionary:attributes];
                status=SecItemAdd((__bridge CFDictionaryRef)item,NULL);
            }
            return status==errSecSuccess?0:-1;
        }
        item[(__bridge id)kSecReturnData]=@YES;
        CFTypeRef ref=NULL;
        if(SecItemCopyMatching((__bridge CFDictionaryRef)item,&ref)!=errSecSuccess)return -1;
        NSData *bytes=CFBridgingRelease(ref);
        if(bytes.length!=sizeof(*account))return -1;
        memcpy(account,bytes.bytes,sizeof(*account));
        return 0;
    }
}

@interface RDWebDAV : NSObject<NSURLSessionDataDelegate>
@property(nonatomic,strong) NSMutableData *body;
@property(nonatomic,strong) dispatch_semaphore_t signal;
@property(nonatomic,copy) NSString *tag;
@property(nonatomic) NSInteger status;
@end
@implementation RDWebDAV
-(void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t willPerformHTTPRedirection:(NSHTTPURLResponse *)r
       newRequest:(NSURLRequest *)request completionHandler:(void (^)(NSURLRequest *))handler {
    handler(nil);
}
-(void)URLSession:(NSURLSession *)s dataTask:(NSURLSessionDataTask *)t didReceiveResponse:(NSURLResponse *)r
       completionHandler:(void (^)(NSURLSessionResponseDisposition))reply {
    NSHTTPURLResponse *http=(NSHTTPURLResponse *)r;
    self.status=http.statusCode;
    self.tag=[http valueForHTTPHeaderField:@"ETag"];
    reply(NSURLSessionResponseAllow);
}
-(void)URLSession:(NSURLSession *)s dataTask:(NSURLSessionDataTask *)t didReceiveData:(NSData *)data {
    if(data.length>RD_DAV_LIMIT-self.body.length){self.status=413;[t cancel];return;}
    [self.body appendData:data];
}
-(void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didCompleteWithError:(NSError *)error {
    if(error&&self.status!=413)self.status=0;
    dispatch_semaphore_signal(self.signal);
}
@end

int dav_exchange(void *ctx,const rd_dav *account,const char *url,const char *upload,size_t length,
                 char *bytes,size_t *received,char etag[192]){
    @autoreleasepool {
        NSURL *source=[NSURL URLWithString:[NSString stringWithUTF8String:url]];
        if(![source.scheme isEqualToString:@"https"]||!source.host.length)return 0;
        NSMutableURLRequest *request=[NSMutableURLRequest requestWithURL:source cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:20];
        char basic[640];
        if(rd_dav_basic(account,basic))return 0;
        [request setValue:[NSString stringWithUTF8String:basic] forHTTPHeaderField:@"Authorization"];
        mbedtls_platform_zeroize(basic,sizeof(basic));
        if(upload){
            [request setHTTPMethod:@"PUT"];
            [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
            [request setValue:[NSString stringWithUTF8String:etag] forHTTPHeaderField:etag[0]=='*'?@"If-None-Match":@"If-Match"];
            request.HTTPBody=[NSData dataWithBytes:upload length:length];
        }
        NSURLSessionConfiguration *options=NSURLSessionConfiguration.ephemeralSessionConfiguration;
        options.URLCredentialStorage=nil;options.HTTPCookieStorage=nil;options.URLCache=nil;
        options.timeoutIntervalForResource=30;
        RDWebDAV *result=[RDWebDAV new];
        result.signal=dispatch_semaphore_create(0);
        result.body=[NSMutableData data];
        NSURLSession *session=[NSURLSession sessionWithConfiguration:options delegate:result delegateQueue:nil];
        [[session dataTaskWithRequest:request] resume];
        if(dispatch_semaphore_wait(result.signal,dispatch_time(DISPATCH_TIME_NOW,35*NSEC_PER_SEC))){
            [session invalidateAndCancel];return 0;
        }
        [session finishTasksAndInvalidate];
        *received=result.body.length;
        if(*received)memcpy(bytes,result.body.bytes,*received);
        const char *tag=result.tag.UTF8String;
        if(tag&&rd_dav_etag(tag))strcpy(etag,tag);
        return (int)result.status;
    }
}
