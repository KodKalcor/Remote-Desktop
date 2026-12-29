#ifndef RD_WAKE_H
#define RD_WAKE_H
#include <stdint.h>
#include <string.h>

/* A wake request targets one unicast MAC supplied by the local user.
   No discovery, saved addresses or remote wake listener. */
static inline int rd_wake_packet(const char *text,uint8_t packet[102]){
    if(!text||!packet)return -1;
    size_t n=strlen(text);
    if(n!=12&&n!=17)return -1;
    int separator=n==17?text[2]:0;
    if(separator&&separator!='-'&&separator!=':')return -1;
    uint8_t mac[6]={0};
    for(int i=0;i<6;i++){
        if(i&&separator&&*text++!=separator)return -1;
        for(int k=0;k<2;k++){
            char ch=*text++;
            int value=ch>='0'&&ch<='9'?ch-'0':ch>='A'&&ch<='F'?ch-'A'+10:
                      ch>='a'&&ch<='f'?ch-'a'+10:-1;
            if(value<0)return -1;
            mac[i]=(uint8_t)(mac[i]*16+value);
        }
    }
    if((mac[0]&1)||!memcmp(mac,(uint8_t[6]){0},6))return -1;
    memset(packet,0xff,6);
    for(int i=1;i<=16;i++)memcpy(packet+6*i,mac,6);
    return 0;
}
#endif
