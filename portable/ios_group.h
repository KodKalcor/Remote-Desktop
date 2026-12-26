#pragma once
#import <Foundation/Foundation.h>
static NSString *const groupName=@"group.dev.kodkalcor.remote";
static NSURL *groupFile(NSString *name) {
    NSURL *base=[[NSFileManager defaultManager] containerURLForSecurityApplicationGroupIdentifier:groupName];
    return [base URLByAppendingPathComponent:name];
}
static BOOL put(NSString *key,NSString *text) {
    NSURL *url=groupFile(key);
    return url && [[text dataUsingEncoding:NSUTF8StringEncoding] writeToURL:url
        options:NSDataWritingAtomic|NSDataWritingFileProtectionComplete error:nil];
}
static NSString *getValue(NSString *key) {
    NSURL *url=groupFile(key);
    return url?[NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:nil]:nil;
}
static void erase(NSString *name) {
    NSURL *url=groupFile(name);
    if(url)[[NSFileManager defaultManager] removeItemAtURL:url error:nil];
}
