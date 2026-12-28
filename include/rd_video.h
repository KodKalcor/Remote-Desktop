#ifndef RD_VIDEO_H
#define RD_VIDEO_H
#include "rd_session.h"
typedef struct rd_video rd_video;
/* Format is a single RD_FRAME_FLAG_*. A zero mask requests JPEG. */
unsigned rd_video_supported(void);
void rd_video_close(rd_video **v);
unsigned rd_video_format(const rd_video *v);
int rd_video_hardware(const rd_video *v);
int rd_video_encode(rd_video **v,unsigned mask,const uint8_t *bgra,int width,int height,int fps,int quality,
                    uint32_t seq,uint64_t time_us,const unsigned char **packet,unsigned *bytes);
int rd_video_decode(rd_video **v,const void *payload,unsigned bytes,rd_frame_info *info,const unsigned char **bgra);
#endif
