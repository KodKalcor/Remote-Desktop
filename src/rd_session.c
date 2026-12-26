#include "rd_session.h"
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>

int rd_pair_new(unsigned char key[16], char code[RD_CODE_SIZE]) {
    if (BCryptGenRandom(NULL, key, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return -1;
    char *p = code;
    for (int i = 0; i < 16; ++i) {
        if (i && !(i % 4)) *p++ = '-';
        snprintf(p, 3, "%02X", key[i]);
        p += 2;
    }
    return 0;
}

int rd_pair_parse(const char *code, unsigned char key[16]) {
    unsigned n = 0;
    memset(key, 0, 16);
    for (; *code; ++code) {
        unsigned char c = (unsigned char)*code;
        if (c == '-' || c == ' ') continue;
        if (n >= 32) return -1;
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'A' && c <= 'F') c = c - 'A' + 10;
        else if (c >= 'a' && c <= 'f') c = c - 'a' + 10;
        else return -1;
        key[n/2] = (unsigned char)((key[n/2] << 4) | c);
        ++n;
    }
    return n == 32 ? 0 : -1;
}

int rd_invitation_parse(const char *text, char room[9], unsigned char key[16]) {
    room[0]=0;
    if (*text=='R' || *text=='r') {
        if (strspn(text+1,"0123456789ABCDEFabcdef")!=8 || text[9]!='-') return -1;
        memcpy(room,text+1,8);
        room[8]=0;
        CharUpperBuffA(room,8);
        text+=10;
    }
    return rd_pair_parse(text,key);
}

int rd_pair_port(const char *text, uint16_t *value) {
    if (!text || !*text || strlen(text) > 5 || text[strspn(text, "0123456789")]) return -1;
    unsigned long p = strtoul(text, NULL, 10);
    if (!p || p > 65535) return -1;
    *value = (uint16_t)p;
    return 0;
}

RECT rd_fit(int w, int h, int fw, int fh) {
    if (w <= 0 || h <= 0 || fw <= 0 || fh <= 0) return (RECT){0};
    int dw = w, dh = h;
    if ((int64_t)w * fh > (int64_t)h * fw) dw = MulDiv(h, fw, fh);
    else dh = MulDiv(w, fh, fw);
    int x = (w-dw)/2, y = (h-dh)/2;
    return (RECT){x, y, x+dw, y+dh};
}

/* The input coordinate space covers exactly the displayed monitor, including
 * both edges, irrespective of the stream resolution or local letterboxing. */
int rd_map_pointer(RECT r, POINT p, int *x, int *y, int clamp) {
    if (r.right-r.left < 2 || r.bottom-r.top < 2 || (!clamp && !PtInRect(&r, p))) return -1;
    p.x = min(max(p.x, r.left), r.right-1);
    p.y = min(max(p.y, r.top), r.bottom-1);
    *x = MulDiv(p.x-r.left, 65535, r.right-r.left-1);
    *y = MulDiv(p.y-r.top, 65535, r.bottom-r.top-1);
    return 0;
}

void rd_input_pack(uint8_t buf[RD_INPUT_SIZE], const rd_input_event *e) {
    uint32_t fields[5] = { e->type };
    if (e->type <= RD_INPUT_MOUSE_WHEEL) {
        fields[1] = e->data.mouse.x;
        fields[2] = e->data.mouse.y;
        fields[3] = e->data.mouse.button;
        fields[4] = e->data.mouse.wheel_delta;
    } else {
        fields[1] = e->data.key.key;
        fields[2] = !!e->data.key.is_extended;
    }
    for (int i = 0; i < 5; ++i) fields[i] = htonl(fields[i]);
    memcpy(buf, fields, sizeof(fields));
}

int rd_input_unpack(const void *payload, size_t size, rd_input_event *e) {
    uint32_t f[5];
    if (!payload || size != sizeof(f)) return -1;
    memcpy(f, payload, sizeof(f));
    for (int i = 0; i < 5; ++i) f[i] = ntohl(f[i]);
    if (f[0] > RD_INPUT_KEY_UP) return -1;
    memset(e, 0, sizeof(*e));
    e->type = (rd_input_type)f[0];
    if (e->type <= RD_INPUT_MOUSE_WHEEL) {
        if (f[1] > 65535 || f[2] > 65535 || f[3] > RD_MOUSE_MIDDLE ||
            (int32_t)f[4] < -2400 || (int32_t)f[4] > 2400) return -1;
        e->data.mouse.x = f[1];
        e->data.mouse.y = f[2];
        e->data.mouse.button = (rd_mouse_button)f[3];
        e->data.mouse.wheel_delta = (int32_t)f[4];
    } else {
        if (f[1] > 254 || !rd_key_to_vk((rd_key_code)f[1]) || f[2] > 1 || f[3] || f[4]) return -1;
        e->data.key.key = (rd_key_code)f[1];
        e->data.key.is_extended = f[2];
    }
    return 0;
}

static int resize_image(rd_image *im, size_t n) {
    if (im->capacity >= n) return 0;
    void *p = realloc(im->pixels, n);
    if (!p) return -1;
    im->pixels = p;
    im->capacity = n;
    return 0;
}

int rd_frame_encode(rd_image *im, const uint8_t *pixels, unsigned w, unsigned h,
                    int quality, uint32_t seq, uint64_t stamp, size_t *packet_size) {
    if (!pixels || !w || !h || w > RD_MAX_DIM || h > RD_MAX_DIM ||
        quality < 1 || quality > 100) return -1;
    if (!im->codec) im->codec = tj3Init(TJINIT_COMPRESS);
    if (!im->codec || tj3Set(im->codec, TJPARAM_QUALITY, quality) ||
        tj3Set(im->codec, TJPARAM_SUBSAMP, TJSAMP_420) ||
        tj3Set(im->codec, TJPARAM_NOREALLOC, 1)) return -1;
    size_t n = tj3JPEGBufSize(w, h, TJSAMP_420);
    if (!n || n > 64*1024*1024 || resize_image(im, n + RD_FRAME_WIRE_HEADER_SIZE)) return -1;
    unsigned char *jpeg = im->pixels + RD_FRAME_WIRE_HEADER_SIZE;
    if (tj3Compress8(im->codec, pixels, w, 0, h, TJPF_BGRA, &jpeg, &n) ||
        n > RD_MAX_PAYLOAD - RD_FRAME_WIRE_HEADER_SIZE) return -1;
    rd_frame_wire_pack(im->pixels, w, h, w*4, RD_FRAME_BGRA32,
                       RD_FRAME_FLAG_JPEG, seq, stamp, (uint32_t)n);
    *packet_size = n + RD_FRAME_WIRE_HEADER_SIZE;
    return 0;
}

int rd_frame_decode(rd_image *im, const void *payload, uint32_t size, rd_frame_info *info) {
    rd_frame_wire_info w;
    if (rd_frame_wire_unpack(payload, size, &w) || w.width > RD_MAX_DIM || w.height > RD_MAX_DIM ||
        w.stride != w.width*4 || w.format != RD_FRAME_BGRA32) return -1;
    const unsigned char *data = (const unsigned char *)payload + RD_FRAME_WIRE_HEADER_SIZE;
    size_t n = (size_t)w.stride * w.height;
    if (w.flags == RD_FRAME_FLAG_RAW) {
        if (n != w.data_size || resize_image(im,n)) return -1;
        memcpy(im->pixels, data, n);
    } else if (w.flags == RD_FRAME_FLAG_JPEG) {
        if (!im->codec) im->codec = tj3Init(TJINIT_DECOMPRESS);
        if (!im->codec || tj3Set(im->codec, TJPARAM_SCANLIMIT, 16) ||
            tj3Set(im->codec, TJPARAM_STOPONWARNING, 1) ||
            tj3DecompressHeader(im->codec, data, w.data_size) ||
            tj3Get(im->codec,TJPARAM_JPEGWIDTH) != (int)w.width ||
            tj3Get(im->codec,TJPARAM_JPEGHEIGHT) != (int)w.height ||
            resize_image(im,n) ||
            tj3Decompress8(im->codec, data, w.data_size, im->pixels, w.stride, TJPF_BGRA)) return -1;
    } else return -1;
    *info = (rd_frame_info){.width=w.width, .height=w.height, .format=RD_FRAME_BGRA32,
                            .stride=w.stride, .data_size=n, .timestamp_us=w.timestamp_us,
                            .frame_number=w.frame_number};
    return 0;
}

void rd_image_free(rd_image *im) {
    if (im->codec) tj3Destroy(im->codec);
    free(im->pixels);
    memset(im, 0, sizeof(*im));
}
