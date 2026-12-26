#include "rd_protocol.h"
#include <string.h>

int rd_displays_pack(uint8_t out[66],const rd_displays *s) {
    if(!out||!s||!s->count||s->count>RD_DISPLAY_LIMIT||!s->active||s->active>s->count)return -1;
    out[0]=s->count;out[1]=s->active;
    for(unsigned i=0;i<s->count;i++) {
        if(!s->width[i]||!s->height[i])return -1;
        uint16_t pair[]={htons(s->width[i]),htons(s->height[i])};
        memcpy(out+2+4*i,pair,4);
    }
    return 2+4*s->count;
}
int rd_displays_unpack(rd_displays *s,const void *payload,uint32_t len) {
    const uint8_t *p=payload;
    if(!s||!p||len<2||p[0]>RD_DISPLAY_LIMIT||!p[1]||p[1]>p[0]||len!=2u+4u*p[0])return -1;
    rd_displays next={.count=p[0],.active=p[1]};
    for(unsigned i=0;i<next.count;i++) {
        uint16_t pair[2];
        memcpy(pair,p+2+4*i,4);
        next.width[i]=ntohs(pair[0]);next.height[i]=ntohs(pair[1]);
        if(!next.width[i]||!next.height[i])return -1;
    }
    *s=next;
    return 0;
}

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

void rd_frame_wire_pack(uint8_t *out, uint32_t width, uint32_t height, uint32_t stride,
                        uint32_t format, uint32_t flags, uint32_t frame_number,
                        uint64_t timestamp_us, uint32_t data_size) {
    uint32_t fields[10];
    fields[0] = htonl(RD_FRAME_MAGIC);
    fields[1] = htonl(width);
    fields[2] = htonl(height);
    fields[3] = htonl(stride);
    fields[4] = htonl(format);
    fields[5] = htonl(flags);
    fields[6] = htonl(frame_number);
    fields[7] = htonl(data_size);
    fields[8] = htonl((uint32_t)(timestamp_us >> 32));
    fields[9] = htonl((uint32_t)(timestamp_us & 0xFFFFFFFFu));
    memcpy(out, fields, sizeof(fields));
}

int rd_frame_wire_unpack(const void *payload, uint32_t payload_size, rd_frame_wire_info *out) {
    if (!payload || !out || payload_size < RD_FRAME_WIRE_HEADER_SIZE) return -1;

    uint32_t fields[10];
    memcpy(fields, payload, sizeof(fields));
    for (int i = 0; i < 10; i++) fields[i] = ntohl(fields[i]);

    if (fields[0] != RD_FRAME_MAGIC) return -1;
    if (fields[1] == 0 || fields[2] == 0 || fields[1] > 16384 || fields[2] > 16384) return -1;
    uint32_t data_size = fields[7];
    if (!data_size || data_size != payload_size - RD_FRAME_WIRE_HEADER_SIZE) return -1;

    out->width = fields[1];
    out->height = fields[2];
    out->stride = fields[3];
    out->format = fields[4];
    out->flags = fields[5];
    out->frame_number = fields[6];
    out->data_size = data_size;
    out->timestamp_us = ((uint64_t)fields[8] << 32) | (uint64_t)fields[9];
    return 0;
}
