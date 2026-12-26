#ifndef RD_CODEX_H
#define RD_CODEX_H
#include "rd_session.h"

#define RD_CALL_LIMIT 8192
#define RD_IMAGE_LIMIT (4*1024*1024)
enum rd_tool { RD_STATUS, RD_SCREENSHOT, RD_MOVE, RD_CLICK, RD_DOUBLE_CLICK, RD_RIGHT_CLICK,
               RD_SCROLL, RD_DRAG, RD_TYPE, RD_PRESS, RD_SHORTCUT, RD_OPEN, RD_TOOL_COUNT };
typedef struct rd_call {
    enum rd_tool tool;
    int x,y,to_x,to_y,steps;
    char argument[1025];
} rd_call;

const char *rd_tool_name(int tool);
const char *rd_tool_schema(int tool);
int rd_parse_call(const void *json, size_t length, int width, int height, rd_call *out);
int rd_call_confirm(HWND panel, const rd_call *call);
int rd_call_execute(const rd_call *call,rd_input_injector *input,int w,int h,
                    int (*apply)(rd_input_event *));

typedef struct rd_bridge {
    HANDLE pipe;
    enum { RD_LISTEN, RD_READING, RD_PENDING, RD_SENT } state;
    ULONGLONG since;
    uint32_t ticket;
} rd_bridge;

void rd_pipe_name(wchar_t name[96]);
int rd_sibling(DWORD pid,const wchar_t *file);
int rd_bridge_open(rd_bridge *bridge);
void rd_bridge_close(rd_bridge *bridge);
void rd_bridge_tick(rd_bridge *bridge,rd_connection *peer,int w,int h,
                    const uint8_t *jpeg,size_t size);
void rd_bridge_answer(rd_bridge *bridge,int success);
int rd_bridge_pending(rd_bridge *bridge,uint32_t ticket);
#endif
