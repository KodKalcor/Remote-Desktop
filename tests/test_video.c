#include "rd_video.h"
#include "rd_pacing.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(v) do { if(!(v)){fprintf(stderr,"%s at %d\n",#v,__LINE__);return 1;} } while(0)
static int roundtrip(int w,int h,unsigned codec){
    unsigned char *src=malloc((size_t)w*h*4);
    rd_video *encoder=NULL,*decoder=NULL;
    CHECK(src);
    unsigned total=0;
    for(int i=1;i<=12;i++){
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            unsigned char *p=src+(y*w+x)*4;
            p[0]=(unsigned char)(y/4);p[1]=(x<w/2)^(i&1)?180:45;p[2]=(unsigned char)(x/6+i);p[3]=255;
        }
        const unsigned char *packet=NULL,*output=NULL;unsigned size=0;
        int ok=rd_video_encode(&encoder,codec,src,w,h,30,80,i,i*33000,&packet,&size);
        if(!ok&&i==1){printf("%s encoder unavailable, will use JPEG\n",codec==4?"AVC":"HEVC");free(src);return 0;}
        CHECK(ok);
        if(i==1)printf("%s %s %dx%d first access unit: %u\n",codec==4?"H.264":"H.265",
                   rd_video_hardware(encoder)?"hardware":"software",w,h,size);
        total+=size;
        rd_frame_info info;
        CHECK(rd_video_decode(&decoder,packet,size,&info,&output));
        CHECK(info.width==(unsigned)w&&info.height==(unsigned)h&&info.frame_number==(unsigned)i);
        unsigned long long diff=0;
        for(int n=0;n<w*h*4;n++)diff+=abs(src[n]-output[n]);
        CHECK(diff<(unsigned long long)w*h*4*12);
    }
    printf("12 frames matched, %u bytes\n",total);
    rd_video_close(&encoder);rd_video_close(&decoder);free(src);return 0;
}
int main(void){
    rd_pacing p={0};
    for(int i=1;i<8;i++){rd_pacing_sent(&p,i,1000*i);rd_pacing_ack(&p,i,1000*i+(i==1?20:430));}
    CHECK(rd_pacing_window(&p)<3&&rd_pacing_quality(&p,80)<80&&rd_pacing_fps(&p,60)<60);
    for(int i=8;i<40;i++){rd_pacing_sent(&p,i,1000*i);rd_pacing_ack(&p,i,1000*i+20);}
    CHECK(!p.level&&rd_pacing_quality(&p,80)==80&&rd_pacing_fps(&p,60)==60);
    unsigned caps=rd_video_supported();printf("Available decoder mask %u\n",caps);
    if(caps&RD_FRAME_FLAG_AVC){CHECK(!roundtrip(640,360,RD_FRAME_FLAG_AVC));CHECK(!roundtrip(1280,720,RD_FRAME_FLAG_AVC));}
    if(caps&RD_FRAME_FLAG_HEVC)CHECK(!roundtrip(1280,720,RD_FRAME_FLAG_HEVC));
    return 0;
}
