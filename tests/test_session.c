#include "rd_session.h"
#include "rd_codex.h"
#include "rd_audio.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed at %d: %s\n",__LINE__,#x); return 1; } } while (0)

static rd_input_event trace[32];
static int used;
static int record(rd_input_event *event) {
    if (used>=32) return -1;
    trace[used++]=*event;
    return 0;
}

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
    rd_call c;
#define CALL(s) rd_parse_call(s,strlen(s),1280,720,&c)
    CHECK(!CALL("{\"name\":\"type_text\",\"arguments\":{\"text\":\"\\u0410\\u0411\"}}"));
    CHECK(strlen(c.argument)==4);
    CHECK(!CALL("{\"name\":\"shortcut\",\"arguments\":{\"keys\":\"Ctrl+S\"}}"));
    CHECK(!CALL("{\"name\":\"click\",\"arguments\":{\"x\":1279,\"y\":719}}"));
    rd_input_injector *input=rd_input_create(NULL);
    CHECK(input && !rd_call_execute(&c,input,1280,720,record));
    CHECK(used==3 && trace[0].data.mouse.x==65535 && trace[0].data.mouse.y==65535);
    CHECK(trace[1].type==RD_INPUT_MOUSE_DOWN && trace[2].type==RD_INPUT_MOUSE_UP);
    CHECK(!CALL("{\"name\":\"drag\",\"arguments\":{\"x\":10,\"y\":20,\"to_x\":0,\"to_y\":0}}"));
    used=0;
    CHECK(!rd_call_execute(&c,input,1280,720,record));
    CHECK(used==19 && trace[18].type==RD_INPUT_MOUSE_UP && trace[18].data.mouse.x==0);
    rd_input_destroy(input);
    rd_sound *audio=NULL;
    uint8_t invalid[8]={0};
    CHECK(rd_sound_play(&audio,invalid,sizeof(invalid))<0);
    CHECK(rd_sound_play(&audio,invalid,7)<0 && !audio);
    CHECK(CALL("{\"name\":\"type_text\",\"arguments\":{\"text\":\"a\\u0000b\"}}"));
    CHECK(CALL("{\"name\":\"click\",\"arguments\":{\"x\":1280,\"y\":0}}"));
    CHECK(CALL("{\"name\":\"click\",\"arguments\":{\"x\":3,\"x\":4,\"y\":0}}"));
    CHECK(CALL("{\"name\":\"scroll\",\"arguments\":{\"x\":12,\"y\":0,\"steps\":200}}"));
    CHECK(CALL("{\"name\":\"press_key\",\"arguments\":{\"key\":\"Unknown\"}}"));
    CHECK(CALL("{\"name\":\"open_app\",\"arguments\":{\"app\":\"other.exe\"}}"));
    CHECK(CALL("{\"name\":\"read_file\",\"arguments\":{}}"));
    CHECK(CALL("{\"name\":\"type_text\",\"arguments\":{\"text\":\"a\\nb\"}}"));
    puts("Pairing, coordinates, input and frame tests passed");
    return 0;
}
