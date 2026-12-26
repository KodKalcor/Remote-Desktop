/* Test-only video source. Windows does not expose a GDI display on the
 * noninteractive desktop used by test_windows. No production target links this. */
#include "rd_screen.h"
#include <stdlib.h>
#include <string.h>

enum { WIDTH=800,HEIGHT=450 };
struct rd_screen_capture { unsigned seq,width; };

int rd_screen_get_monitors(rd_monitor_info *out,int max_count) {
    if(!out||max_count<1)return 0;
    *out=(rd_monitor_info){.width=WIDTH,.height=HEIGHT,.index=0,.is_primary=1};
    if(max_count==1)return 1;
    out[1]=(rd_monitor_info){.width=640,.height=HEIGHT,.index=1,.x=-640};
    return 2;
}
rd_screen_capture *rd_screen_create(const rd_screen_config *cfg) {
    if(cfg->monitor_index<0||cfg->monitor_index>1)return NULL;
    rd_screen_capture *capture=calloc(1,sizeof(rd_screen_capture));
    if(capture)capture->width=cfg->monitor_index?640:WIDTH;
    return capture;
}
void rd_screen_destroy(rd_screen_capture *capture) { free(capture); }
int rd_screen_capture_frame(rd_screen_capture *capture,rd_frame_info *info,void *buffer,size_t bytes) {
    if(!capture || bytes<capture->width*HEIGHT*4)return -1;
    unsigned w=capture->width;
    *info=(rd_frame_info){.format=RD_FRAME_BGRA32,.width=w,.height=HEIGHT,
        .stride=w*4,.data_size=w*HEIGHT*4,.frame_number=++capture->seq};
    memset(buffer,w==WIDTH?63:85,w*HEIGHT*4);
    memset((unsigned char*)buffer+w*4*(capture->seq%(HEIGHT-10)),190,w*4*10);
    return 0;
}
