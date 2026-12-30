#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

/* Document pickers on iOS run on the SDL main thread. Copy only a document
 * selected by its owner. No directory bookmark survives a session. */
@interface RDFileChoice : NSObject <UIDocumentPickerDelegate>
@property(nonatomic,strong) NSURL *file;
@property(nonatomic,strong) NSURL *directory;
@property(nonatomic,strong) UIDocumentPickerViewController *dialog;
@property(nonatomic,copy) NSString *result;
@property(nonatomic) BOOL importing;
@end
static RDFileChoice *choice;

@implementation RDFileChoice
- (void)finish:(NSString *)name {
    if(!self.importing||!name.length)[NSFileManager.defaultManager removeItemAtURL:self.file error:nil];
    if(self.directory)[NSFileManager.defaultManager removeItemAtURL:self.directory error:nil];
    self.result=name;self.dialog=nil;
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller {
    [self finish:@""];
}
- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    if(!self.importing){[self finish:urls.count?@"saved":@""];return;}
    NSURL *url=urls.firstObject;
    NSNumber *size=nil,*regular=nil;
    [url getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
    [url getResourceValue:&regular forKey:NSURLIsRegularFileKey error:nil];
    BOOL ok=regular.boolValue&&size&&size.unsignedLongLongValue<=256ULL*1024*1024&&
        [url.lastPathComponent lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<256&&
        [NSFileManager.defaultManager copyItemAtURL:url toURL:self.file error:nil];
    [self finish:ok?url.lastPathComponent:@""];
}
@end
static UIWindow *currentWindow(void) {
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes)
        if([scene isKindOfClass:UIWindowScene.class]&&scene.activationState==UISceneActivationStateForegroundActive)
            for(UIWindow *window in ((UIWindowScene*)scene).windows)if(window.isKeyWindow)return window;
    return nil;
}
int phone_document(int op,const char *path,const char *name,char result[256]) {
    if(op==4){
        UIView *v=currentWindow().rootViewController.view;
        CGRect area=UIEdgeInsetsInsetRect(v.bounds,v.safeAreaInsets);
        CGFloat h=area.size.height;
        CGFloat ime=CGRectGetHeight(CGRectIntersection(area,v.keyboardLayoutGuide.layoutFrame));
        return h>1&&ime>h/6?(int)(1000*ime/h):0;
    }
    if(!op){
        if(!choice)return -1;
        if(!choice.result)return 0;
        BOOL ok=choice.result.length&&[choice.result getCString:result maxLength:256 encoding:NSUTF8StringEncoding];
        choice=nil;return ok?1:-1;
    }
    if(op==3){
        if(choice.importing){
            [choice.dialog dismissViewControllerAnimated:YES completion:nil];
            [choice finish:@""];choice=nil;
        }
        return 1;
    }
    UIViewController *root=currentWindow().rootViewController;
    if(!root||root.presentedViewController||choice.dialog)return -1;
    choice=[RDFileChoice new];choice.importing=op==1;
    choice.file=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    if(choice.importing) {
        choice.dialog=[[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:YES];
    } else {
        NSFileManager *fm=NSFileManager.defaultManager;
        NSURL *temp=[fm.temporaryDirectory URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        NSString *leaf=[NSString stringWithUTF8String:name];
        if(!leaf.length||![leaf isEqual:leaf.lastPathComponent]||
           ![fm createDirectoryAtURL:temp withIntermediateDirectories:NO attributes:nil error:nil])return -1;
        choice.directory=temp;
        NSURL *file=[temp URLByAppendingPathComponent:leaf];
        if(![fm moveItemAtURL:choice.file toURL:file error:nil]){[choice finish:@""];return -1;}
        choice.file=file;
        choice.dialog=[[UIDocumentPickerViewController alloc] initForExportingURLs:@[file] asCopy:YES];
    }
    choice.dialog.delegate=choice;
    choice.dialog.modalPresentationStyle=UIModalPresentationFullScreen;
    [root presentViewController:choice.dialog animated:YES completion:nil];
    return 1;
}
