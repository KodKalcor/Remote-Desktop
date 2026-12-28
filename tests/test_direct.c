#include "rd_direct.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"%s failed at %d\n",#x,__LINE__);return 1;} }while(0)
static int run(int mismatch){
    uint8_t key[32]={4};
    rd_direct *a=rd_direct_open(1,key,NULL,1);
    key[11]=(uint8_t)mismatch;
    rd_direct *b=rd_direct_open(0,key,NULL,1);
    CHECK(a&&b);
    uint8_t sdp[RD_DIRECT_SIGNAL];
    int exchange=0;
    for(int i=0;i<500&&!(rd_direct_ready(a)&&rd_direct_ready(b));i++){
        int n=rd_direct_offer(a,sdp);
        if(n){CHECK(n>0&&!rd_direct_answer(b,sdp,n));exchange++;}
        n=rd_direct_offer(b,sdp);
        if(n){CHECK(n>0&&!rd_direct_answer(a,sdp,n));exchange++;}
        Sleep(10);
    }
    CHECK(exchange==2&&rd_direct_ready(a)&&rd_direct_ready(b));
    uint8_t packet[23214];
    for(unsigned i=0;i<sizeof(packet);i++)packet[i]=(uint8_t)i;
    for(unsigned frame=1;frame<=8;frame++){
        rd_frame_wire_pack(packet,320,180,1280,0,RD_FRAME_FLAG_JPEG,frame,frame*1000,sizeof(packet)-40);
        CHECK(rd_direct_send(a,frame,packet,sizeof(packet),900));
        CHECK(rd_direct_pending(a));
        uint8_t *plain=NULL;uint32_t size=0;
        const uint8_t *retry=NULL;
        if(!mismatch&&frame<8){
            for(int i=0;i<100&&!rd_direct_read(b,frame,&plain,&size);i++)Sleep(5);
            CHECK(plain&&size==sizeof(packet)&&!memcmp(packet,plain,size));
            free(plain);
            CHECK(!rd_direct_read(b,frame,&plain,&size));
            rd_direct_confirm(b,frame);
            uint32_t ack=0;
            for(int i=0;i<100&&!(ack=rd_direct_get_ack(a));i++)Sleep(5);
            CHECK(ack==frame);
            rd_direct_acked(a,frame);
            CHECK(!rd_direct_pending(a)&&!rd_direct_retry(a,1200,&retry,&size));
        }else{
            Sleep(40);
            if(mismatch)CHECK(!rd_direct_read(b,frame,&plain,&size));
            CHECK(!rd_direct_retry(a,990,&retry,&size));
            CHECK(rd_direct_retry(a,1200,&retry,&size));
            CHECK(size==sizeof(packet)&&!memcmp(packet,retry,size)&&!rd_direct_ready(a));
            break;
        }
    }
    rd_direct_close(&a);rd_direct_close(&b);return 0;
}
int main(void){
    CHECK(!rd_transport_init());
    CHECK(!run(0));CHECK(!run(1));
    puts("ICE on loopback, authenticated fragments, ACK, replay and TLS fallback passed.");
    return 0;
}
