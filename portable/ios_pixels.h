#pragma once
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
static unsigned char limit_byte(int x,int lo,int hi){return x<lo?lo:x>hi?hi:x;}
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
            *d++=limit_byte(l+359*v/256,0,255);*d++=limit_byte(l-(88*u+183*v)/256,0,255);
            *d++=limit_byte(l+454*u/256,0,255);
        }
    } else buf=nil;
    CVPixelBufferUnlockBaseAddress(pix,kCVPixelBufferLock_ReadOnly);
    return buf;
}
