#ifndef RD_INPUT_H
#define RD_INPUT_H

#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
#include <windows.h>
#endif

/* Input event types */
typedef enum rd_input_type {
    RD_INPUT_MOUSE_MOVE = 0,
    RD_INPUT_MOUSE_DOWN,
    RD_INPUT_MOUSE_UP,
    RD_INPUT_MOUSE_WHEEL,
    RD_INPUT_KEY_DOWN,
    RD_INPUT_KEY_UP,
    RD_INPUT_TEXT,        /* Unicode text input */
    RD_INPUT_TOUCH_DOWN,
    RD_INPUT_TOUCH_UP,
    RD_INPUT_TOUCH_MOVE
} rd_input_type;

/* Mouse buttons */
typedef enum rd_mouse_button {
    RD_MOUSE_LEFT = 0,
    RD_MOUSE_RIGHT,
    RD_MOUSE_MIDDLE,
    RD_MOUSE_X1,
    RD_MOUSE_X2
} rd_mouse_button;

/* Key codes (Windows Virtual Key Codes subset) */
typedef enum rd_key_code {
    RD_KEY_UNKNOWN = 0,
    RD_KEY_BACKSPACE = 0x08,
    RD_KEY_TAB = 0x09,
    RD_KEY_ENTER = 0x0D,
    RD_KEY_SHIFT = 0x10,
    RD_KEY_CTRL = 0x11,
    RD_KEY_ALT = 0x12,
    RD_KEY_PAUSE = 0x13,
    RD_KEY_CAPSLOCK = 0x14,
    RD_KEY_ESCAPE = 0x1B,
    RD_KEY_SPACE = 0x20,
    RD_KEY_PAGE_UP = 0x21,
    RD_KEY_PAGE_DOWN = 0x22,
    RD_KEY_END = 0x23,
    RD_KEY_HOME = 0x24,
    RD_KEY_LEFT = 0x25,
    RD_KEY_UP = 0x26,
    RD_KEY_RIGHT = 0x27,
    RD_KEY_DOWN = 0x28,
    RD_KEY_PRINT_SCREEN = 0x2C,
    RD_KEY_INSERT = 0x2D,
    RD_KEY_DELETE = 0x2E,
    RD_KEY_0 = 0x30, RD_KEY_1, RD_KEY_2, RD_KEY_3, RD_KEY_4,
    RD_KEY_5, RD_KEY_6, RD_KEY_7, RD_KEY_8, RD_KEY_9,
    RD_KEY_A = 0x41, RD_KEY_B, RD_KEY_C, RD_KEY_D, RD_KEY_E, RD_KEY_F,
    RD_KEY_G, RD_KEY_H, RD_KEY_I, RD_KEY_J, RD_KEY_K, RD_KEY_L, RD_KEY_M,
    RD_KEY_N, RD_KEY_O, RD_KEY_P, RD_KEY_Q, RD_KEY_R, RD_KEY_S, RD_KEY_T,
    RD_KEY_U, RD_KEY_V, RD_KEY_W, RD_KEY_X, RD_KEY_Y, RD_KEY_Z,
    RD_KEY_LWIN = 0x5B, RD_KEY_RWIN = 0x5C, RD_KEY_APPS = 0x5D,
    RD_KEY_NUMPAD0 = 0x60, RD_KEY_NUMPAD1, RD_KEY_NUMPAD2, RD_KEY_NUMPAD3,
    RD_KEY_NUMPAD4, RD_KEY_NUMPAD5, RD_KEY_NUMPAD6, RD_KEY_NUMPAD7,
    RD_KEY_NUMPAD8, RD_KEY_NUMPAD9,
    RD_KEY_MULTIPLY = 0x6A, RD_KEY_ADD = 0x6B, RD_KEY_SEPARATOR = 0x6C,
    RD_KEY_SUBTRACT = 0x6D, RD_KEY_DECIMAL = 0x6E, RD_KEY_DIVIDE = 0x6F,
    RD_KEY_F1 = 0x70, RD_KEY_F2, RD_KEY_F3, RD_KEY_F4, RD_KEY_F5, RD_KEY_F6,
    RD_KEY_F7, RD_KEY_F8, RD_KEY_F9, RD_KEY_F10, RD_KEY_F11, RD_KEY_F12,
    RD_KEY_NUMLOCK = 0x90, RD_KEY_SCROLL = 0x91,
    RD_KEY_LSHIFT = 0xA0, RD_KEY_RSHIFT = 0xA1,
    RD_KEY_LCONTROL = 0xA2, RD_KEY_RCONTROL = 0xA3,
    RD_KEY_LMENU = 0xA4, RD_KEY_RMENU = 0xA5
} rd_key_code;

/* Mouse event data */
typedef struct rd_mouse_event {
    int x, y;                 /* Absolute screen coordinates */
    int dx, dy;               /* Relative movement */
    rd_mouse_button button;   /* For down/up events */
    int wheel_delta;          /* For wheel events (WHEEL_DELTA = 120) */
    uint32_t flags;           /* Absolute/relative, etc. */
} rd_mouse_event;

/* Keyboard event data */
typedef struct rd_key_event {
    rd_key_code key;          /* Virtual key code */
    uint32_t scan_code;       /* Hardware scan code */
    int is_extended;          /* Extended key (right ctrl, alt, etc.) */
    int repeat_count;         /* Repeat count for held keys */
} rd_key_event;

/* Text input event data */
typedef struct rd_text_event {
    uint32_t codepoint;       /* Unicode codepoint */
} rd_text_event;

/* Touch event data */
typedef struct rd_touch_event {
    int id;                   /* Touch point ID */
    int x, y;                 /* Screen coordinates */
    float pressure;           /* Pressure (0.0-1.0) */
} rd_touch_event;

/* Generic input event */
typedef struct rd_input_event {
    rd_input_type type;
    uint64_t timestamp_us;
    union {
        rd_mouse_event mouse;
        rd_key_event key;
        rd_text_event text;
        rd_touch_event touch;
    } data;
} rd_input_event;

/* Input injection context */
typedef struct rd_input_injector rd_input_injector;

/* Configuration */
typedef struct rd_input_config {
    int enable_mouse;
    int enable_keyboard;
    int enable_touch;
    int coordinate_mode;      /* 0 = absolute, 1 = relative */
    int screen_width;         /* For coordinate conversion */
    int screen_height;
    int block_input;          /* Block local input while remote controlling */
} rd_input_config;

/* Create input injector */
rd_input_injector *rd_input_create(const rd_input_config *config);

/* Destroy input injector */
void rd_input_destroy(rd_input_injector *injector);

/* Inject a single input event */
int rd_input_inject(rd_input_injector *injector, const rd_input_event *event);

/* Inject multiple events atomically */
int rd_input_inject_batch(rd_input_injector *injector, const rd_input_event *events, size_t count);

/* Convenience functions */
int rd_input_mouse_move(rd_input_injector *injector, int x, int y, int absolute);
int rd_input_mouse_button(rd_input_injector *injector, rd_mouse_button button, int down);
int rd_input_mouse_wheel(rd_input_injector *injector, int delta);
int rd_input_key(rd_input_injector *injector, rd_key_code key, int down);
int rd_input_text(rd_input_injector *injector, const char *utf8_text);
int rd_input_key_combo(rd_input_injector *injector, const rd_key_code *keys, size_t count, int down);

/* Get current cursor position */
int rd_input_get_cursor_pos(int *x, int *y);

/* Set cursor position directly */
int rd_input_set_cursor_pos(int x, int y);

/* Block/unblock local input (Windows: BlockInput) */
int rd_input_block_local(rd_input_injector *injector, int block);

/* ---- Touch injection and gestures (Windows 8+) ---- */

/* Raw touch point events */
int rd_input_touch(rd_input_injector *injector, int id, int x, int y, int down);
int rd_input_touch_move(rd_input_injector *injector, int id, int x, int y);
int rd_input_touch_up(rd_input_injector *injector, int id);

/* Returns 1 if touch injection is available on this system */
int rd_input_touch_available(rd_input_injector *injector);

/* Gesture helpers */
int rd_input_touch_tap(rd_input_injector *injector, int x, int y);
int rd_input_touch_double_tap(rd_input_injector *injector, int x, int y);
int rd_input_touch_long_press(rd_input_injector *injector, int x, int y, int duration_ms);
int rd_input_touch_swipe(rd_input_injector *injector, int x1, int y1, int x2, int y2, int duration_ms);
int rd_input_touch_pinch(rd_input_injector *injector, int cx, int cy, int start_distance, int end_distance, int duration_ms);
int rd_input_touch_drag(rd_input_injector *injector, int x1, int y1, int x2, int y2, int duration_ms);

/* Key code conversion helpers */
rd_key_code rd_key_from_vk(int vk);
int rd_key_to_vk(rd_key_code key);
const char *rd_key_name(rd_key_code key);

#endif