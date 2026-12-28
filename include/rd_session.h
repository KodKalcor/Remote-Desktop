#ifndef RD_SESSION_H
#define RD_SESSION_H

#include "rd_transport.h"
#include "rd_screen.h"
#include "rd_input.h"
#include "rd_port.h"

#define RD_ACCESS_VIEW 1
#define RD_ACCESS_CONTROL 2
#define RD_ACCESS_AI 4
#define RD_ACCESS_EXCHANGE 8
#define RD_ACCESS_SOUND 16
#define RD_ACCESS_FILES_ONLY 32
#define RD_MAX_DIM 2560
#define RD_INPUT_SIZE 20
#define RD_CODE_SIZE 40

int rd_pair_new(unsigned char key[16], char code[RD_CODE_SIZE]);
int rd_pair_parse(const char *code, unsigned char key[16]);
int rd_invitation_parse(const char *text, char room[9], unsigned char key[16]);
RECT rd_fit(int w, int h, int fw, int fh);
int rd_map_pointer(RECT view, POINT point, int *x, int *y, int clamp);
void rd_input_pack(uint8_t buf[RD_INPUT_SIZE], const rd_input_event *event);
int rd_input_unpack(const void *payload, size_t size, rd_input_event *event);

typedef struct rd_image {
    void *codec;
    uint8_t *pixels;
    size_t capacity;
} rd_image;

int rd_frame_encode(rd_image *image, const uint8_t *pixels, unsigned width, unsigned height,
                    int quality, uint32_t seq, uint64_t stamp, size_t *packet_size);
int rd_frame_decode(rd_image *image, const void *payload, uint32_t size, rd_frame_info *info);
void rd_image_free(rd_image *image);

int rd_prompt(HWND owner, const wchar_t *title, const wchar_t *label, wchar_t *text, int capacity);
int rd_exchange_send(HWND owner, rd_connection *peer, rd_message_type type);
int rd_exchange_receive(HWND owner, rd_connection *peer, rd_message_type type, const void *payload, uint32_t size);
int rd_chat_route(MSG *msg);
void rd_chat_close(void);
HWND rd_chat_dock(HWND parent,rd_connection *peer);
int rd_clip_set(HWND owner, const wchar_t *text);

typedef struct rd_transfer {
    HANDLE file;
    uint64_t size, offset;
    int receiving,printing;
    struct rd_resume *resume;
    struct rd_folder *folder;
    wchar_t path[MAX_PATH], partial[MAX_PATH];
} rd_transfer;

typedef void (*rd_report)(const wchar_t *);
int rd_file_offer(rd_transfer *t,HWND owner,rd_connection *peer,rd_report report);
int rd_file_metadata(const uint8_t *p,uint32_t n,wchar_t name[MAX_PATH],uint64_t *size);
int rd_file_offer_selected(rd_transfer *t,HWND owner,rd_connection *peer,rd_report report,const wchar_t *path);
int rd_print_offer(rd_transfer *t,HWND owner,rd_connection *peer,rd_report report);
int rd_file_message(rd_transfer *t,HWND owner,rd_connection *peer,rd_message_type type,
                    const void *payload,uint32_t bytes,rd_report report);
void rd_file_close(rd_transfer *t);
void rd_file_tick(rd_transfer *t,rd_connection *peer,rd_report report);
int rd_folder_offer(rd_transfer *t,HWND owner,rd_report report,const wchar_t *path);
void rd_folder_cancel(struct rd_folder **job);
int rd_folder_ready(struct rd_folder **job,HANDLE *file,wchar_t name[MAX_PATH]);

#endif
