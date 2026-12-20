#include "rd_protocol.h"
#include <string.h>

static int send_all(int fd, const void *data, uint32_t size) {
    const char *p = (const char *)data;
    while (size) {
        int n = send(fd, p, (int)size, 0);
        if (n <= 0) return -1;
        p += n; size -= (uint32_t)n;
    }
    return 0;
}

static int receive_all(int fd, void *data, uint32_t size) {
    char *p = (char *)data;
    while (size) {
        int n = recv(fd, p, (int)size, 0);
        if (n <= 0) return -1;
        p += n; size -= (uint32_t)n;
    }
    return 0;
}

int rd_send_message(int fd, rd_message_type type, const void *payload, uint32_t size) {
    if (size > RD_MAX_PAYLOAD) return -1;
    rd_message_header h = {htonl(size), htons((uint16_t)type), htons(RD_PROTOCOL_VERSION)};
    if (send_all(fd, &h, sizeof(h)) != 0) return -1;
    return size ? send_all(fd, payload, size) : 0;
}

int rd_receive_message(int fd, rd_message_header *h, void *payload, uint32_t capacity) {
    rd_message_header wire;
    if (receive_all(fd, &wire, sizeof(wire)) != 0) return -1;
    h->payload_size = ntohl(wire.payload_size);
    h->type = ntohs(wire.type);
    h->version = ntohs(wire.version);
    if (h->version != RD_PROTOCOL_VERSION || h->payload_size > capacity || h->payload_size > RD_MAX_PAYLOAD) return -2;
    return h->payload_size ? receive_all(fd, payload, h->payload_size) : 0;
}
