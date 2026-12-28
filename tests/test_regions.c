/* Synthetic BGRA frames only. Exercise the same change tracking as the live
 * capture code without accessing a display or requiring a GPU. */
#include "../src/rd_screen.c"
#define CHECK(v) do { if(!(v)){fprintf(stderr,"Region check failed on line %d: %s\n",__LINE__,#v);return 1;} } while(0)
static int full(const rd_frame_info *f){
    return f->dirty_rect_count==1&&!f->dirty_rects[0].x&&!f->dirty_rects[0].y&&
        f->dirty_rects[0].width==f->width&&f->dirty_rects[0].height==f->height;
}
int main(void){
    rd_screen_capture c={0};
    InitializeCriticalSection(&c.frame_lock);
    uint8_t pixels[67*71*4]={0};
    rd_frame_info info={.width=67,.height=71,.stride=67*4,.data_size=sizeof(pixels)};
    remember_frame(&c,pixels,&info);
    CHECK(!c.prev_frame);
    c.config.enable_dirty_detection=1;
    remember_frame(&c,pixels,&info);
    CHECK(full(&info));
    remember_frame(&c,pixels,&info);
    CHECK(info.dirty_rect_count==0);
    pixels[sizeof(pixels)-3]=1;
    remember_frame(&c,pixels,&info);
    CHECK(info.dirty_rect_count==1&&info.dirty_rects[0].x==64&&info.dirty_rects[0].y==64);
    CHECK(info.dirty_rects[0].width==3&&info.dirty_rects[0].height==7);
    memset(pixels,255,sizeof(pixels));
    remember_frame(&c,pixels,&info);
    CHECK(full(&info));
    info.width=71;info.height=67;info.stride=71*4;
    remember_frame(&c,pixels,&info);
    CHECK(full(&info));
    info.width=15;info.height=15;info.stride=15*4;info.data_size=15*15*4;
    remember_frame(&c,pixels,&info);
    CHECK(full(&info));
    info.width=67;info.height=71;info.stride=67*4;info.data_size=sizeof(pixels);
    remember_frame(&c,pixels,&info);
    CHECK(full(&info));
    rd_screen_request_keyframe(&c);
    CHECK(!c.prev_frame);
    remember_frame(&c,pixels,&info);
    CHECK(full(&info));
    rd_screen_request_keyframe(&c);
    DeleteCriticalSection(&c.frame_lock);
    puts("Screen change tracking covers overflow, rotation, resize, keyframes and partial edge tiles");
    return 0;
}
