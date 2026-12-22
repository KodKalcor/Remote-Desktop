#ifndef RD_PROTOCOL_H
#define RD_PROTOCOL_H

#include <stdint.h>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <arpa/inet.h>
#endif

#define RD_PROTOCOL_VERSION 1u
#define RD_MAX_PAYLOAD (1024u * 1024u)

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
