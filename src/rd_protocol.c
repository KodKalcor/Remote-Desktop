#include "rd_protocol.h"
#include "rd_size.h"
#include <string.h>

typedef uint32_t rd_wire_fields[10];
static_assert(sizeof(rd_message_header) == 8, "Unexpected message header layout");
static_assert(sizeof(rd_wire_fields) == RD_FRAME_WIRE_HEADER_SIZE);
static_assert(RD_DISPLAY_LIMIT <= UINT8_MAX);
static_assert(RD_DISPLAYS_WIRE_SIZE == 2 + RD_DISPLAY_LIMIT * 2 * sizeof(uint16_t));

int rd_displays_pack(uint8_t out[RD_DISPLAYS_WIRE_SIZE],const rd_displays *s) {
    if(!out||!s||!s->count||s->count>RD_DISPLAY_LIMIT||!s->active||s->active>s->count)return -1;
    out[0]=s->count;out[1]=s->active;
    for(unsigned i=0;i<s->count;i++) {
        if(!s->width[i]||!s->height[i])return -1;
        uint16_t pair[]={htons(s->width[i]),htons(s->height[i])};
        memcpy(out+2+sizeof(pair)*i,pair,sizeof(pair));
    }
    return 2+4*s->count;
}
int rd_displays_unpack(rd_displays *s,const void *payload,uint32_t len) {
    const uint8_t *p=payload;
    if(!s||!p||len<2||p[0]>RD_DISPLAY_LIMIT||!p[1]||p[1]>p[0]||len!=2u+4u*p[0])return -1;
    rd_displays next={.count=p[0],.active=p[1]};
    for(unsigned i=0;i<next.count;i++) {
        uint16_t pair[2];
        memcpy(pair,p+2+sizeof(pair)*i,sizeof(pair));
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
    const rd_wire_fields fields = {
        htonl(RD_FRAME_MAGIC), htonl(width), htonl(height), htonl(stride),
        htonl(format), htonl(flags), htonl(frame_number), htonl(data_size),
        htonl((uint32_t)(timestamp_us >> 32)), htonl((uint32_t)timestamp_us)
    };
    memcpy(out, fields, sizeof(fields));
}

int rd_frame_wire_unpack(const void *payload, uint32_t payload_size, rd_frame_wire_info *out) {
    if (!payload || !out || payload_size < RD_FRAME_WIRE_HEADER_SIZE) return -1;

    rd_wire_fields fields;
    memcpy(fields, payload, sizeof(fields));
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) fields[i] = ntohl(fields[i]);

    if (fields[0] != RD_FRAME_MAGIC) return -1;
    if (!fields[1] || !fields[2] || fields[1] > RD_FRAME_DIM_LIMIT ||
        fields[2] > RD_FRAME_DIM_LIMIT) return -1;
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
