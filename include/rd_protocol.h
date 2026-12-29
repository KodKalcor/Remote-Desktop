#ifndef RD_PROTOCOL_H
#define RD_PROTOCOL_H

#include <stdint.h>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <arpa/inet.h>
#endif

#define RD_PROTOCOL_VERSION 2u
/* v11 peers acknowledge a switch before a fresh password TLS handshake.
 * Earlier Windows peers support a one-way switch only. */
#define RD_WIN11 "rd11-win"
#define RD_MOBILE11 "rd11-phone"
#define RD_PORT11 "rd11-portable"
#define RD_WIN9 "rd9-win"
#define RD_WIN8 "rd8-win"
#define RD_WIN7 "rd7-win"
#define RD_WIN6 "rd6-win"
#define RD_MOBILE6 "rd6-phone"
#define RD_PORT6 "rd6-portable"
#define RD_PHONE_PROTOCOL "rd4-phone"
#define RD_LOGIN_PROTOCOL "rd3-password-login"
#define RD_DISPLAY_PROTOCOL "rd2-displays"
#define RD_DISPLAY_LIMIT 16
#define RD_DISPLAYS_WIRE_SIZE (2u + 4u * RD_DISPLAY_LIMIT)
typedef struct rd_displays {
    uint8_t count,active; /* Wire IDs are 1-based. */
    uint16_t width[RD_DISPLAY_LIMIT],height[RD_DISPLAY_LIMIT];
} rd_displays;
[[nodiscard]] int rd_displays_pack(uint8_t out[RD_DISPLAYS_WIRE_SIZE],const rd_displays *screens);
[[nodiscard]] int rd_displays_unpack(rd_displays *screens,const void *payload,uint32_t len);
#define RD_MAX_PAYLOAD (16u * 1024u * 1024u)

/* Raw video frame wire format (RD_MSG_SCREEN_FRAME).
 * Packet = rd_frame_wire_packet header (40 bytes) followed by tightly packed
 * pixel data (BGRA32 for RD_FRAME_FLAG_RAW). All header fields are big-endian. */
#define RD_FRAME_MAGIC 0x52444652u  /* "RDFR" */
#define RD_FRAME_FLAG_RAW 0x00000001u
#define RD_FRAME_FLAG_JPEG 0x00000002u
#define RD_FRAME_FLAG_AVC 0x00000004u
#define RD_FRAME_FLAG_HEVC 0x00000008u
#define RD_FRAME_WIRE_HEADER_SIZE 40u

typedef struct rd_frame_wire_info {
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t format;
    uint32_t flags;
    uint32_t frame_number;
    uint32_t data_size;
    uint64_t timestamp_us;
} rd_frame_wire_info;

void rd_frame_wire_pack(uint8_t *out, uint32_t width, uint32_t height, uint32_t stride,
                        uint32_t format, uint32_t flags, uint32_t frame_number,
                        uint64_t timestamp_us, uint32_t data_size);
[[nodiscard]] int rd_frame_wire_unpack(const void *payload, uint32_t payload_size, rd_frame_wire_info *out);

typedef enum rd_message_type {
    RD_MSG_HELLO = 1,
    RD_MSG_AUTH = 2,
    RD_MSG_AUTH_RESPONSE = 3,
    RD_MSG_SCREEN_FRAME = 4,
    RD_MSG_INPUT = 5,
    RD_MSG_AI_COMMAND = 6,
    RD_MSG_AI_RESPONSE = 7,
    RD_MSG_CLIPBOARD = 8,
    RD_MSG_FILE_TRANSFER = 9,
    RD_MSG_DISCONNECT = 10,
    RD_MSG_ACCESS = 11,
    RD_MSG_QUALITY = 12,
    RD_MSG_RELEASE = 13,
    RD_MSG_PING = 14,
    RD_MSG_PONG = 15,
    RD_MSG_CHAT = 16,
    RD_MSG_ACK = 17,
    RD_MSG_AI_CONFIRM = 18,
    RD_MSG_AI_COMMIT = 19,
    RD_MSG_FILE_STATE = 20,
    RD_MSG_FILE_DATA = 21,
    RD_MSG_SOUND = 22,
    RD_MSG_SOUND_REQUEST = 23,
    RD_MSG_FILE_SESSION = 24,
    RD_MSG_SELECT_DISPLAY = 25,
    RD_MSG_DISPLAY_CHANGED = 26,
    RD_MSG_TOTP_REQUEST = 27,
    RD_MSG_TOTP_CODE = 28,
    RD_MSG_PRINT_JOB = 29,
    RD_MSG_DISPLAYS = 30,
    RD_MSG_PASSWORD_LOGIN = 31,
    RD_MSG_SWITCH_LOGIN = 32, /* empty request, empty acknowledgement on v11 */
    RD_MSG_TYPE_TEXT = 33,
    RD_MSG_CURSOR = 34,
    RD_MSG_VIDEO_FORMAT = 35,
    RD_MSG_DIRECT = 36,
    RD_MSG_DEVICE = 37,
    RD_MSG_AGENT_SCOPE = 38,
    RD_MSG_AGENT_TEXT = 39,
    RD_MSG_ERROR = 255
} rd_message_type;

typedef struct rd_message_header {
    uint32_t payload_size;
    uint16_t type;
    uint16_t version;
} rd_message_header;

int rd_send_message(int socket_fd, rd_message_type type, const void *payload, uint32_t size);
int rd_receive_message(int socket_fd, rd_message_header *header, void *payload, uint32_t capacity);

#endif
