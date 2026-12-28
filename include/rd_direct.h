#ifndef RD_DIRECT_H
#define RD_DIRECT_H
#include "rd_identity.h"

/* The application sends these signals only inside an authenticated TLS session.
 * The initial request contains no candidates. Both sides must explicitly opt in. */
enum { RD_ICE_WANT=1, RD_ICE_ACCEPT, RD_ICE_SDP, RD_ICE_OFF };
#define RD_DIRECT_KEY 32
#define RD_DIRECT_SIGNAL 4097
#define RD_STUN_PORT 21118
typedef struct rd_direct rd_direct;
int rd_network_option(const wchar_t *name);
void rd_network_options(HWND window,int save);
rd_direct *rd_direct_open(int sender,const uint8_t *key,const char *stun,int test_local);
void rd_direct_close(rd_direct **link);
int rd_direct_offer(rd_direct *link,uint8_t *out);
int rd_direct_answer(rd_direct *link,const uint8_t *data,size_t size);
int rd_direct_ready(rd_direct *link);
int rd_direct_send(rd_direct *link,uint32_t seq,const uint8_t *packet,uint32_t size,ULONGLONG now);
int rd_direct_retry(rd_direct *link,ULONGLONG now,const uint8_t **data,uint32_t *size);
int rd_direct_pending(rd_direct *link);
int rd_direct_read(rd_direct *link,uint32_t seq,uint8_t **data,uint32_t *size);
void rd_direct_confirm(rd_direct *link,uint32_t seq);
uint32_t rd_direct_get_ack(rd_direct *link);
void rd_direct_acked(rd_direct *link,uint32_t seq);
#endif
