#ifndef RD_PASSWORD_H
#define RD_PASSWORD_H

#include <string.h>

#define RD_PASSWORD_LEN 16
#define RD_PASSWORD_ALPHABET "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
#define RD_PERSONAL_MIN 8
static_assert(sizeof(RD_PASSWORD_ALPHABET)==33,"password alphabet must have 32 symbols");

/* Only one-time codes are case insensitive. Never fold or remove separators
 * from a personal password, even when it resembles a one-time code. */
static inline int rd_normalize_temporary(const char *text,unsigned char *out) {
    size_t n=0;
    for(;*text;text++) {
        unsigned char c=(unsigned char)*text;
        if(c==' '||c=='-')continue;
        if(c>='a'&&c<='z')c-='a'-'A';
        if(!strchr(RD_PASSWORD_ALPHABET,c)||n==RD_PASSWORD_LEN)return -1;
        if(out)out[n]=c;
        ++n;
    }
    return n==RD_PASSWORD_LEN?0:-1;
}

[[nodiscard]] static inline bool rd_personal_valid(const char *s) {
    if (!s) return false;
    size_t letters=0;
    for(const unsigned char *p=(const unsigned char*)s;*p;p++) {
        if(*p<32||*p==127)return false;
        if(*p!=' '&&(*p&192)!=128)letters++;
    }
    return letters>=RD_PERSONAL_MIN && strlen(s)<=192;
}
#endif
