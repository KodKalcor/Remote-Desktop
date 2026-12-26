#include "rd_session.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed at %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void) {
    unsigned char key[16], parsed[16];
    char code[RD_CODE_SIZE];
    CHECK(!rd_pair_new(key,code));
    CHECK(!rd_pair_parse(code,parsed) && !memcmp(key,parsed,16));
    CHECK(rd_pair_parse("password123",parsed));
    CHECK(rd_pair_parse("0123456789abcdef0123456789abcdef0",parsed));
    uint16_t port;
    CHECK(!rd_pair_port("21117",&port) && port==21117);
    CHECK(rd_pair_port("65536",&port) && rd_pair_port("-1",&port) && rd_pair_port("0",&port));

    RECT r=rd_fit(1000,1000,1920,1080);
    int x,y;
    CHECK(r.left==0 && r.right==1000 && r.bottom-r.top==563);
    CHECK(rd_map_pointer(r,(POINT){500,0},&x,&y,0));
    CHECK(!rd_map_pointer(r,(POINT){0,r.top},&x,&y,0) && !x && !y);
    CHECK(!rd_map_pointer(r,(POINT){999,r.bottom-1},&x,&y,0) && x==65535 && y==65535);
    CHECK(!rd_map_pointer(r,(POINT){1000,1000},&x,&y,1) && x==65535 && y==65535);
    rd_input_event e={.type=RD_INPUT_MOUSE_WHEEL}, copy;
    e.data.mouse.x=30000;
    e.data.mouse.wheel_delta=-120;
    unsigned char buf[RD_INPUT_SIZE];
    rd_input_pack(buf,&e);
    CHECK(!rd_input_unpack(buf,sizeof(buf),&copy) && copy.data.mouse.x==30000 && copy.data.mouse.wheel_delta==-120);
    CHECK(rd_input_unpack(buf,sizeof(buf)-1,&copy));
    buf[4]=1;
    CHECK(rd_input_unpack(buf,sizeof(buf),&copy));
    e=(rd_input_event){.type=RD_INPUT_KEY_DOWN};
    e.data.key.key=RD_KEY_ENTER;
    rd_input_pack(buf,&e);
    CHECK(!rd_input_unpack(buf,sizeof(buf),&copy) && copy.data.key.key==RD_KEY_ENTER);
    buf[19]=1;
    CHECK(rd_input_unpack(buf,sizeof(buf),&copy));

    rd_image enc={0},dec={0};
    unsigned char pixels[63*47*4];
    memset(pixels,111,sizeof(pixels));
    size_t n;
    rd_frame_info info;
    CHECK(!rd_frame_encode(&enc,pixels,63,47,80,74,5000000000ULL,&n));
    CHECK(n<sizeof(pixels) && !rd_frame_decode(&dec,enc.pixels,n,&info));
    CHECK(info.width==63 && info.height==47 && info.frame_number==74 && info.timestamp_us==5000000000ULL);
    CHECK(dec.pixels[0]>=109 && dec.pixels[0]<=113);
    CHECK(rd_frame_decode(&dec,enc.pixels,n-1,&info));
    rd_frame_wire_pack(enc.pixels,62,47,248,0,RD_FRAME_FLAG_JPEG,1,1,n-RD_FRAME_WIRE_HEADER_SIZE);
    CHECK(rd_frame_decode(&dec,enc.pixels,n,&info));
    rd_image_free(&enc);
    rd_image_free(&dec);
    puts("Pairing, coordinates, input and frame tests passed");
    return 0;
}
