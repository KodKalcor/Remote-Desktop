/* Test-only video source. Windows does not expose a GDI display on the
 * noninteractive desktop used by test_windows. No production target links this. */
#include "rd_screen.h"
#include <stdlib.h>
#include <string.h>

enum { WIDTH=800,HEIGHT=450 };
struct rd_screen_capture { unsigned seq; };

int rd_screen_get_monitors(rd_monitor_info *out,int max_count) {
    if(!out||max_count<1)return 0;
    *out=(rd_monitor_info){.width=WIDTH,.height=HEIGHT,.index=0,.is_primary=1};
    return 1;
}
rd_screen_capture *rd_screen_create(const rd_screen_config *cfg) {
    if(cfg->monitor_index!=0)return NULL;
    return calloc(1,sizeof(rd_screen_capture));
}
void rd_screen_destroy(rd_screen_capture *capture) { free(capture); }
int rd_screen_capture_frame(rd_screen_capture *capture,rd_frame_info *info,void *buffer,size_t bytes) {
    if(!capture || bytes<WIDTH*HEIGHT*4)return -1;
    *info=(rd_frame_info){.format=RD_FRAME_BGRA32,.width=WIDTH,.height=HEIGHT,
        .stride=WIDTH*4,.data_size=WIDTH*HEIGHT*4,.frame_number=++capture->seq};
    memset(buffer,63,WIDTH*HEIGHT*4);
    memset((unsigned char*)buffer+WIDTH*4*(capture->seq%(HEIGHT-10)),190,WIDTH*4*10);
    return 0;
}
