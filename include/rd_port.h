#ifndef RD_PORT_H
#define RD_PORT_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RD_RELAY_PORT 21118

[[nodiscard]] static inline int rd_pair_port(const char *text, uint16_t *value) {
    if (!text || !value || !*text || strlen(text) > 5 || text[strspn(text, "0123456789")]) return -1;
    unsigned long p = strtoul(text, nullptr, 10);
    if (!p || p > 65535) return -1;
    *value = (uint16_t)p;
    return 0;
}
#endif
