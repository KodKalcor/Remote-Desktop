#include "rd_protocol.h"
#include "rd_size.h"
#include "rd_password.h"
#include "rd_port.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static_assert(__STDC_VERSION__ >= 202311L, "Compile as ISO C23");
static_assert(sizeof(rd_message_header) == 8);
static_assert(RD_DISPLAYS_WIRE_SIZE == 66);
static_assert(RD_FRAME_WIRE_HEADER_SIZE == 40);

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); return 1; \
} } while (false)

int main(void) {
    size_t bytes = 7;
    CHECK(!rd_size_add(SIZE_MAX, 1, &bytes) && bytes == 7);
    CHECK(!rd_size_mul(SIZE_MAX / 2 + 1, 2, &bytes) && bytes == 7);
    CHECK(rd_size_mul(SIZE_MAX, 0, &bytes) && !bytes);
    CHECK(rd_size_add(SIZE_MAX - 1, 1, &bytes) && bytes == SIZE_MAX);
    CHECK(rd_size_mul(1, SIZE_MAX, &bytes) && bytes == SIZE_MAX);
    CHECK(rd_bgra_size(1920, 1080, &bytes) && bytes == 8294400);
    CHECK(rd_bgra_size(16384, 16384, &bytes) && bytes == 1073741824);
    CHECK(!rd_bgra_size(INT_MAX, INT_MAX, &bytes));
    CHECK(!rd_bgra_size(16385, 1, &bytes));
    CHECK(!rd_bgra_size(1, 0, &bytes) && !rd_bgra_size(-1, 640, &bytes));

    /* Fixed RD2 bytes, independent of the current packer and host endianness. */
    const uint8_t expected[] = {
        'R','D','F','R', 0,0,0,2, 0,0,0,1, 0,0,0,8,
        0,0,0,0, 0,0,0,1, 0,0,0,7, 0,0,0,8,
        1,2,3,4, 5,6,7,8
    };
    static_assert(sizeof(expected) == RD_FRAME_WIRE_HEADER_SIZE);
    uint8_t frame[sizeof(expected) + 8] = {};
    const uint64_t stamp = UINT64_C(0x0102030405060708);
    rd_frame_wire_pack(frame, 2, 1, 8, 0, RD_FRAME_FLAG_RAW, 7, stamp, 8);
    CHECK(!memcmp(frame, expected, sizeof(expected)));
    rd_frame_wire_info info = {};
    CHECK(!rd_frame_wire_unpack(frame, sizeof(frame), &info));
    CHECK(info.width == 2 && info.height == 1 && info.stride == 8);
    CHECK(info.timestamp_us == stamp && info.frame_number == 7 && info.data_size == 8);
    CHECK(rd_frame_wire_unpack(frame, sizeof(frame) - 1, &info) < 0);
    CHECK(rd_frame_wire_unpack(frame, sizeof(frame), nullptr) < 0);
    rd_frame_wire_pack(frame, 16385, 1, 8, 0, RD_FRAME_FLAG_RAW, 7, stamp, 8);
    CHECK(rd_frame_wire_unpack(frame, sizeof(frame), &info) < 0);

    rd_displays displays = {.count = RD_DISPLAY_LIMIT, .active = RD_DISPLAY_LIMIT};
    for (unsigned i = 0; i < RD_DISPLAY_LIMIT; ++i) {
        displays.width[i] = 1920 + i;
        displays.height[i] = 1080 + i;
    }
    uint8_t list[RD_DISPLAYS_WIRE_SIZE] = {};
    CHECK(rd_displays_pack(list, &displays) == (int)sizeof(list));
    CHECK(list[0] == 16 && list[1] == 16 && list[2] == 7 && list[3] == 128);
    rd_displays result = {};
    CHECK(!rd_displays_unpack(&result, list, sizeof(list)));
    CHECK(result.active == 16 && result.width[15] == 1935 && result.height[15] == 1095);
    CHECK(rd_displays_unpack(&result, list, sizeof(list) - 1) < 0);
    list[0]++;
    CHECK(rd_displays_unpack(&result, list, sizeof(list)) < 0);
    CHECK(result.active == 16 && result.count == 16);

    uint16_t port = 0;
    CHECK(!rd_pair_port("65535", &port) && port == 65535);
    CHECK(rd_pair_port("65536", &port) < 0 && rd_pair_port("1", nullptr) < 0);
    CHECK(rd_personal_valid("12345678") && !rd_personal_valid(nullptr));
    printf("ISO C23 (__STDC_VERSION__=%ld), packet and size checks passed\n", (long)__STDC_VERSION__);
    return 0;
}
