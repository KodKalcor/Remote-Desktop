#ifndef RD_HEALTH_H
#define RD_HEALTH_H
#include <stdint.h>
/* Local diagnostics for the two configured relay endpoints only. No desktop
 * ID, authentication or session data is exchanged. The values measure TCP
 * handshakes, not the end-to-end delay of an active session. */
typedef struct rd_health {
    char host[2][256];
    uint16_t port[2];
    int ms[2]; /* -2 unconfigured, -1 no response, >=0 handshake time */
} rd_health;
void rd_health_measure(rd_health *sample);
#endif
