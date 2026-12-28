#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0603  /* Windows 8.1+ for touch injection */
#endif
#endif
#include "rd_input.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>

/* Touch injection API (Win8+) loaded dynamically so older systems still run */
typedef BOOL (WINAPI *InitializeTouchInjectionFn)(UINT32, DWORD);
typedef BOOL (WINAPI *InjectTouchInputFn)(UINT32, const POINTER_TOUCH_INFO *);

/* Input injector internal structure */
struct rd_input_injector {
    rd_input_config config;
    int screen_width;
    int screen_height;
    int local_input_blocked;
    INPUT *input_buffer;
    size_t buffer_size;
    size_t buffer_capacity;
    /* Touch injection state */
    InitializeTouchInjectionFn touch_init;
    InjectTouchInputFn touch_inject;
    int touch_available;
    int touch_initialized;
    UINT32 next_touch_id;
    struct { int down; int x; int y; } touch_points[10];
};

/* Initialize touch injection lazily; returns 1 if usable */
static int touch_ensure_init(rd_input_injector *inj) {
    if (inj->touch_initialized) return inj->touch_available;
    inj->touch_initialized = 1;
    HMODULE user32 = GetModuleHandleA("user32.dll");
    if (user32) {
        FARPROC init = GetProcAddress(user32, "InitializeTouchInjection");
        FARPROC inject = GetProcAddress(user32, "InjectTouchInput");
        _Static_assert(sizeof(init) == sizeof(inj->touch_init), "Unexpected function pointer size");
        _Static_assert(sizeof(inject) == sizeof(inj->touch_inject), "Unexpected function pointer size");
        memcpy(&inj->touch_init, &init, sizeof(init));
        memcpy(&inj->touch_inject, &inject, sizeof(inject));
    }
    if (inj->touch_init && inj->touch_inject) {
        if (inj->touch_init(10, 3 /* TOUCH_FEEDBACK_DEFAULT */)) {
            inj->touch_available = 1;
        }
    }
    return inj->touch_available;
}

/* Build a POINTER_TOUCH_INFO for a point and state */
static void touch_fill_info(POINTER_TOUCH_INFO *ti, UINT32 id, int x, int y, int state, int is_down) {
    memset(ti, 0, sizeof(*ti));
    ti->pointerInfo.pointerType = PT_TOUCH;
    ti->pointerInfo.pointerId = id;
    ti->pointerInfo.pointerFlags = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
    if (state == 0) {          /* touch down */
        ti->pointerInfo.pointerFlags |= POINTER_FLAG_DOWN | POINTER_FLAG_UPDATE;
        ti->touchFlags = 0;
    } else if (state == 1) {    /* touch move */
        ti->pointerInfo.pointerFlags |= POINTER_FLAG_UPDATE;
        ti->touchFlags = 0;
    } else {                   /* touch up */
        ti->pointerInfo.pointerFlags = POINTER_FLAG_UP;
        ti->pointerInfo.pointerFlags &= ~(POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT);
    }
    ti->touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION | TOUCH_MASK_PRESSURE;
    ti->rcContact.left = x - 2;
    ti->rcContact.top = y - 2;
    ti->rcContact.right = x + 2;
    ti->rcContact.bottom = y + 2;
    ti->orientation = 90;
    ti->pressure = is_down ? 32000 : 0;
    ti->pointerInfo.ptPixelLocation.x = x;
    ti->pointerInfo.ptPixelLocation.y = y;
}

/* Map our key codes to Windows VK */
static WORD key_to_vk(rd_key_code key) {
    /* Most codes match Windows VK directly */
    if (key >= RD_KEY_0 && key <= RD_KEY_9) return (WORD)key;
    if (key >= RD_KEY_A && key <= RD_KEY_Z) return (WORD)key;
    if (key >= RD_KEY_NUMPAD0 && key <= RD_KEY_NUMPAD9) return (WORD)key;
    if (key >= RD_KEY_F1 && key <= RD_KEY_F12) return (WORD)key;

    if ((key >= VK_OEM_1 && key <= VK_OEM_3) ||
        (key >= VK_OEM_4 && key <= VK_OEM_8) || key == VK_OEM_102) return (WORD)key;
    switch (key) {
        case RD_KEY_BACKSPACE: return VK_BACK;
        case RD_KEY_TAB: return VK_TAB;
        case RD_KEY_ENTER: return VK_RETURN;
        case RD_KEY_SHIFT: return VK_SHIFT;
        case RD_KEY_CTRL: return VK_CONTROL;
        case RD_KEY_ALT: return VK_MENU;
        case RD_KEY_PAUSE: return VK_PAUSE;
        case RD_KEY_CAPSLOCK: return VK_CAPITAL;
        case RD_KEY_ESCAPE: return VK_ESCAPE;
        case RD_KEY_SPACE: return VK_SPACE;
        case RD_KEY_PAGE_UP: return VK_PRIOR;
        case RD_KEY_PAGE_DOWN: return VK_NEXT;
        case RD_KEY_END: return VK_END;
        case RD_KEY_HOME: return VK_HOME;
        case RD_KEY_LEFT: return VK_LEFT;
        case RD_KEY_UP: return VK_UP;
        case RD_KEY_RIGHT: return VK_RIGHT;
        case RD_KEY_DOWN: return VK_DOWN;
        case RD_KEY_PRINT_SCREEN: return VK_SNAPSHOT;
        case RD_KEY_INSERT: return VK_INSERT;
        case RD_KEY_DELETE: return VK_DELETE;
        case RD_KEY_MULTIPLY: return VK_MULTIPLY;
        case RD_KEY_ADD: return VK_ADD;
        case RD_KEY_SEPARATOR: return VK_SEPARATOR;
        case RD_KEY_SUBTRACT: return VK_SUBTRACT;
        case RD_KEY_DECIMAL: return VK_DECIMAL;
        case RD_KEY_DIVIDE: return VK_DIVIDE;
        case RD_KEY_NUMLOCK: return VK_NUMLOCK;
        case RD_KEY_SCROLL: return VK_SCROLL;
        case RD_KEY_LSHIFT: return VK_LSHIFT;
        case RD_KEY_RSHIFT: return VK_RSHIFT;
        case RD_KEY_LCONTROL: return VK_LCONTROL;
        case RD_KEY_RCONTROL: return VK_RCONTROL;
        case RD_KEY_LMENU: return VK_LMENU;
        case RD_KEY_RMENU: return VK_RMENU;
        case RD_KEY_LWIN: return VK_LWIN;
        case RD_KEY_RWIN: return VK_RWIN;
        case RD_KEY_APPS: return VK_APPS;
        default: return 0;
    }
}

/* Map Windows VK to our key codes */
static rd_key_code vk_to_key(WORD vk) {
    if (vk >= '0' && vk <= '9') return (rd_key_code)(RD_KEY_0 + (vk - '0'));
    if (vk >= 'A' && vk <= 'Z') return (rd_key_code)(RD_KEY_A + (vk - 'A'));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return (rd_key_code)(RD_KEY_NUMPAD0 + (vk - VK_NUMPAD0));
    if (vk >= VK_F1 && vk <= VK_F12) return (rd_key_code)(RD_KEY_F1 + (vk - VK_F1));

    switch (vk) {
        case VK_BACK: return RD_KEY_BACKSPACE;
        case VK_TAB: return RD_KEY_TAB;
        case VK_RETURN: return RD_KEY_ENTER;
        case VK_SHIFT: return RD_KEY_SHIFT;
        case VK_CONTROL: return RD_KEY_CTRL;
        case VK_MENU: return RD_KEY_ALT;
        case VK_PAUSE: return RD_KEY_PAUSE;
        case VK_CAPITAL: return RD_KEY_CAPSLOCK;
        case VK_ESCAPE: return RD_KEY_ESCAPE;
        case VK_SPACE: return RD_KEY_SPACE;
        case VK_PRIOR: return RD_KEY_PAGE_UP;
        case VK_NEXT: return RD_KEY_PAGE_DOWN;
        case VK_END: return RD_KEY_END;
        case VK_HOME: return RD_KEY_HOME;
        case VK_LEFT: return RD_KEY_LEFT;
        case VK_UP: return RD_KEY_UP;
        case VK_RIGHT: return RD_KEY_RIGHT;
        case VK_DOWN: return RD_KEY_DOWN;
        case VK_SNAPSHOT: return RD_KEY_PRINT_SCREEN;
        case VK_INSERT: return RD_KEY_INSERT;
        case VK_DELETE: return RD_KEY_DELETE;
        case VK_MULTIPLY: return RD_KEY_MULTIPLY;
        case VK_ADD: return RD_KEY_ADD;
        case VK_SEPARATOR: return RD_KEY_SEPARATOR;
        case VK_SUBTRACT: return RD_KEY_SUBTRACT;
        case VK_DECIMAL: return RD_KEY_DECIMAL;
        case VK_DIVIDE: return RD_KEY_DIVIDE;
        case VK_NUMLOCK: return RD_KEY_NUMLOCK;
        case VK_SCROLL: return RD_KEY_SCROLL;
        case VK_LSHIFT: return RD_KEY_LSHIFT;
        case VK_RSHIFT: return RD_KEY_RSHIFT;
        case VK_LCONTROL: return RD_KEY_LCONTROL;
        case VK_RCONTROL: return RD_KEY_RCONTROL;
        case VK_LMENU: return RD_KEY_LMENU;
        case VK_RMENU: return RD_KEY_RMENU;
        case VK_LWIN: return RD_KEY_LWIN;
        case VK_RWIN: return RD_KEY_RWIN;
        case VK_APPS: return RD_KEY_APPS;
        default: return RD_KEY_UNKNOWN;
    }
}

/* Convert mouse button to Windows flags */
static DWORD mouse_button_to_down_flag(rd_mouse_button button) {
    switch (button) {
        case RD_MOUSE_LEFT: return MOUSEEVENTF_LEFTDOWN;
        case RD_MOUSE_RIGHT: return MOUSEEVENTF_RIGHTDOWN;
        case RD_MOUSE_MIDDLE: return MOUSEEVENTF_MIDDLEDOWN;
        case RD_MOUSE_X1: return MOUSEEVENTF_XDOWN | (XBUTTON1 << 16);
        case RD_MOUSE_X2: return MOUSEEVENTF_XDOWN | (XBUTTON2 << 16);
        default: return 0;
    }
}

static DWORD mouse_button_to_up_flag(rd_mouse_button button) {
    switch (button) {
        case RD_MOUSE_LEFT: return MOUSEEVENTF_LEFTUP;
        case RD_MOUSE_RIGHT: return MOUSEEVENTF_RIGHTUP;
        case RD_MOUSE_MIDDLE: return MOUSEEVENTF_MIDDLEUP;
        case RD_MOUSE_X1: return MOUSEEVENTF_XUP | (XBUTTON1 << 16);
        case RD_MOUSE_X2: return MOUSEEVENTF_XUP | (XBUTTON2 << 16);
        default: return 0;
    }
}

/* Ensure buffer capacity */
static int ensure_buffer(rd_input_injector *inj, size_t needed) {
    if (inj->buffer_capacity >= needed) return 0;
    size_t new_cap = needed > 16 ? needed : 16;
    INPUT *new_buf = realloc(inj->input_buffer, new_cap * sizeof(INPUT));
    if (!new_buf) return -1;
    inj->input_buffer = new_buf;
    inj->buffer_capacity = new_cap;
    return 0;
}

rd_input_injector *rd_input_create(const rd_input_config *config) {
    rd_input_injector *inj = calloc(1, sizeof(rd_input_injector));
    if (!inj) return NULL;

    if (config) {
        inj->config = *config;
    } else {
        inj->config.enable_mouse = 1;
        inj->config.enable_keyboard = 1;
        inj->config.enable_touch = 0;
        inj->config.coordinate_mode = 0;  /* absolute */
        inj->config.screen_width = GetSystemMetrics(SM_CXSCREEN);
        inj->config.screen_height = GetSystemMetrics(SM_CYSCREEN);
        inj->config.block_input = 0;
    }

    inj->screen_width = inj->config.screen_width > 0 ? inj->config.screen_width : GetSystemMetrics(SM_CXSCREEN);
    inj->screen_height = inj->config.screen_height > 0 ? inj->config.screen_height : GetSystemMetrics(SM_CYSCREEN);
    if (!inj->screen_width || !inj->screen_height) { free(inj); return NULL; }

    return inj;
}

void rd_input_destroy(rd_input_injector *inj) {
    if (!inj) return;
    if (inj->local_input_blocked) {
        BlockInput(FALSE);
    }
    free(inj->input_buffer);
    free(inj);
}

int rd_input_inject(rd_input_injector *inj, const rd_input_event *event) {
    return rd_input_inject_batch(inj, event, 1);
}

int rd_input_inject_batch(rd_input_injector *inj, const rd_input_event *events, size_t count) {
    if (!inj || !events || count == 0) return -1;

    if (count > 65536) return -1;
    size_t slots = 0;
    for (size_t i = 0; i < count; ++i) {
        if (events[i].type == RD_INPUT_KEY_UP || events[i].type == RD_INPUT_KEY_DOWN) {
            int repeat = events[i].data.key.repeat_count;
            if (repeat < 0 || repeat > 32) return -1;
            slots += repeat ? repeat : 1;
        } else slots += events[i].type == RD_INPUT_TEXT ? 2 : 1;
    }
    if (ensure_buffer(inj, slots) != 0) return -1;

    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        const rd_input_event *e = &events[i];
        INPUT *in = &inj->input_buffer[used];

        switch (e->type) {
            case RD_INPUT_MOUSE_MOVE: {
                in->type = INPUT_MOUSE;
                in->mi.dx = e->data.mouse.x;
                in->mi.dy = e->data.mouse.y;
                in->mi.mouseData = 0;
                in->mi.dwFlags = MOUSEEVENTF_MOVE;
                if (e->data.mouse.flags & 1) {  /* absolute */
                    in->mi.dwFlags |= MOUSEEVENTF_ABSOLUTE;
                    /* Convert to 0-65535 range */
                    in->mi.dx = (LONG)((e->data.mouse.x * 65535) / inj->screen_width);
                    in->mi.dy = (LONG)((e->data.mouse.y * 65535) / inj->screen_height);
                } else {
                    in->mi.dx = e->data.mouse.dx;
                    in->mi.dy = e->data.mouse.dy;
                }
                in->mi.time = 0;
                in->mi.dwExtraInfo = 0;
                used++;
                break;
            }

            case RD_INPUT_MOUSE_DOWN: {
                in->type = INPUT_MOUSE;
                in->mi.dx = 0;
                in->mi.dy = 0;
                in->mi.mouseData = 0;
                in->mi.dwFlags = mouse_button_to_down_flag(e->data.mouse.button);
                in->mi.time = 0;
                in->mi.dwExtraInfo = 0;
                used++;
                break;
            }

            case RD_INPUT_MOUSE_UP: {
                in->type = INPUT_MOUSE;
                in->mi.dx = 0;
                in->mi.dy = 0;
                in->mi.mouseData = 0;
                in->mi.dwFlags = mouse_button_to_up_flag(e->data.mouse.button);
                in->mi.time = 0;
                in->mi.dwExtraInfo = 0;
                used++;
                break;
            }

            case RD_INPUT_MOUSE_WHEEL: {
                in->type = INPUT_MOUSE;
                in->mi.dx = 0;
                in->mi.dy = 0;
                in->mi.mouseData = e->data.mouse.wheel_delta;
                in->mi.dwFlags = MOUSEEVENTF_WHEEL;
                in->mi.time = 0;
                in->mi.dwExtraInfo = 0;
                used++;
                break;
            }

            case RD_INPUT_KEY_DOWN:
            case RD_INPUT_KEY_UP: {
                WORD vk = key_to_vk(e->data.key.key);
                if (vk == 0) break;

                in->type = INPUT_KEYBOARD;
                in->ki.wVk = vk;
                in->ki.wScan = e->data.key.scan_code ? e->data.key.scan_code : MapVirtualKey(vk, MAPVK_VK_TO_VSC);
                in->ki.dwFlags = 0;
                if (e->data.key.is_extended) in->ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
                if (e->type == RD_INPUT_KEY_UP) in->ki.dwFlags |= KEYEVENTF_KEYUP;
                in->ki.time = 0;
                in->ki.dwExtraInfo = 0;
                used++;

                /* Handle repeat count */
                for (int r = 1; r < e->data.key.repeat_count; r++) {
                    inj->input_buffer[used] = *in;
                    used++;
                }
                break;
            }

            case RD_INPUT_TEXT: {
                /* Unicode text input via WM_CHAR simulation */
                /* SendInput doesn't directly support text, so we use key events */
                /* For proper Unicode, we'd need to send WM_CHAR messages to target window */
                /* This is a simplified version using key events */
                uint32_t cp = e->data.text.codepoint;
                if (cp <= 0xFFFF) {
                    in->type = INPUT_KEYBOARD;
                    in->ki.wVk = 0;
                    in->ki.wScan = (WORD)cp;
                    in->ki.dwFlags = KEYEVENTF_UNICODE;
                    in->ki.time = 0;
                    in->ki.dwExtraInfo = 0;
                    used++;

                    /* Key up */
                    inj->input_buffer[used] = *in;
                    inj->input_buffer[used].ki.dwFlags |= KEYEVENTF_KEYUP;
                    used++;
                }
                break;
            }

            case RD_INPUT_TOUCH_DOWN:
            case RD_INPUT_TOUCH_UP:
            case RD_INPUT_TOUCH_MOVE: {
                /* Touch injection via InjectTouchInput (Win8+) */
                if (!inj->config.enable_touch) break;
                if (!touch_ensure_init(inj)) break;

                int id = e->data.touch.id;
                if (id < 0 || id >= 10) id = 0;
                int state = (e->type == RD_INPUT_TOUCH_DOWN) ? 0 :
                            (e->type == RD_INPUT_TOUCH_MOVE) ? 1 : 2;
                POINTER_TOUCH_INFO ti;
                touch_fill_info(&ti, (UINT32)id, e->data.touch.x, e->data.touch.y,
                                state, state == 0);
                inj->touch_inject(1, &ti);
                break;
            }

            default:
                break;
        }
    }

    if (used > 0) {
        UINT sent = SendInput((UINT)used, inj->input_buffer, sizeof(INPUT));
        return (sent == used) ? 0 : -1;
    }

    return 0;
}

/* Convenience functions */
int rd_input_mouse_move(rd_input_injector *inj, int x, int y, int absolute) {
    rd_input_event event = {0};
    event.type = RD_INPUT_MOUSE_MOVE;
    event.data.mouse.x = x;
    event.data.mouse.y = y;
    event.data.mouse.flags = absolute ? 1 : 0;
    return rd_input_inject(inj, &event);
}

int rd_input_mouse_button(rd_input_injector *inj, rd_mouse_button button, int down) {
    rd_input_event event = {0};
    event.type = down ? RD_INPUT_MOUSE_DOWN : RD_INPUT_MOUSE_UP;
    event.data.mouse.button = button;
    return rd_input_inject(inj, &event);
}

int rd_input_mouse_wheel(rd_input_injector *inj, int delta) {
    rd_input_event event = {0};
    event.type = RD_INPUT_MOUSE_WHEEL;
    event.data.mouse.wheel_delta = delta;
    return rd_input_inject(inj, &event);
}

int rd_input_key(rd_input_injector *inj, rd_key_code key, int down) {
    rd_input_event event = {0};
    event.type = down ? RD_INPUT_KEY_DOWN : RD_INPUT_KEY_UP;
    event.data.key.key = key;
    return rd_input_inject(inj, &event);
}

int rd_input_text(rd_input_injector *inj, const char *utf8_text) {
    if (!inj || !utf8_text) return -1;

    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_text, -1, NULL, 0);
    if (n <= 1 || n > 65536) return -1;
    WCHAR *text = calloc(n, sizeof(*text));
    rd_input_event *ev = calloc(n, sizeof(*ev));
    int rc = -1;
    if (text && ev && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_text, -1, text, n)) {
        for (int i = 0; i < n-1; ++i) {
            ev[i].type = RD_INPUT_TEXT;
            ev[i].data.text.codepoint = text[i];
        }
        rc = rd_input_inject_batch(inj, ev, n-1);
    }
    free(text);
    free(ev);
    return rc;
}

int rd_input_key_combo(rd_input_injector *inj, const rd_key_code *keys, size_t count, int down) {
    if (!inj || !keys || count == 0) return -1;

    /* Press/release keys in order (modifiers first for down, reverse for up) */
    for (size_t i = 0; i < count; i++) {
        size_t idx = down ? i : (count - 1 - i);
        if (rd_input_key(inj, keys[idx], down) != 0) return -1;
    }
    return 0;
}

int rd_input_get_cursor_pos(int *x, int *y) {
    POINT pt;
    if (GetCursorPos(&pt)) {
        if (x) *x = pt.x;
        if (y) *y = pt.y;
        return 0;
    }
    return -1;
}

int rd_input_set_cursor_pos(int x, int y) {
    return SetCursorPos(x, y) ? 0 : -1;
}

int rd_input_block_local(rd_input_injector *inj, int block) {
    if (!inj) return -1;
    BOOL result = BlockInput(block);
    if (result) {
        inj->local_input_blocked = block;
        return 0;
    }
    return -1;
}

/* ============================================================================
 * Touch injection and gestures (Windows 8+)
 * ========================================================================== */

/* Send a raw touch state directly; returns 0 on success */
static int touch_send(rd_input_injector *inj, int id, int x, int y, int state) {
    if (!inj) return -1;
    if (!touch_ensure_init(inj)) return -1;
    POINTER_TOUCH_INFO ti;
    touch_fill_info(&ti, (UINT32)id, x, y, state, state == 0);
    return inj->touch_inject(1, &ti) ? 0 : -1;
}

int rd_input_touch_available(rd_input_injector *inj) {
    if (!inj) return 0;
    return touch_ensure_init(inj);
}

int rd_input_touch(rd_input_injector *inj, int id, int x, int y, int down) {
    return touch_send(inj, id, x, y, down ? 0 : 2);
}

int rd_input_touch_move(rd_input_injector *inj, int id, int x, int y) {
    return touch_send(inj, id, x, y, 1);
}

int rd_input_touch_up(rd_input_injector *inj, int id) {
    /* Need last known position for the up event; use 0,0 fallback */
    return touch_send(inj, id, 0, 0, 2);
}

/* Interpolate a straight line of touch moves between two points */
static void touch_interpolate(rd_input_injector *inj, int id,
                              int x1, int y1, int x2, int y2, int duration_ms) {
    int steps = duration_ms / 15;
    if (steps < 1) steps = 1;
    if (steps > 120) steps = 120;
    for (int i = 1; i <= steps; i++) {
        int x = x1 + (x2 - x1) * i / steps;
        int y = y1 + (y2 - y1) * i / steps;
        touch_send(inj, id, x, y, 1);
        Sleep((DWORD)(duration_ms / steps));
    }
}

int rd_input_touch_tap(rd_input_injector *inj, int x, int y) {
    if (!inj || !touch_ensure_init(inj)) return -1;
    touch_send(inj, 0, x, y, 0);
    Sleep(20);
    touch_send(inj, 0, x, y, 2);
    return 0;
}

int rd_input_touch_double_tap(rd_input_injector *inj, int x, int y) {
    if (rd_input_touch_tap(inj, x, y) != 0) return -1;
    Sleep(80);
    return rd_input_touch_tap(inj, x, y);
}

int rd_input_touch_long_press(rd_input_injector *inj, int x, int y, int duration_ms) {
    if (!inj || !touch_ensure_init(inj)) return -1;
    touch_send(inj, 0, x, y, 0);
    Sleep((DWORD)(duration_ms > 0 ? duration_ms : 600));
    touch_send(inj, 0, x, y, 2);
    return 0;
}

int rd_input_touch_swipe(rd_input_injector *inj, int x1, int y1, int x2, int y2, int duration_ms) {
    if (!inj || !touch_ensure_init(inj)) return -1;
    touch_send(inj, 0, x1, y1, 0);
    touch_interpolate(inj, 0, x1, y1, x2, y2, duration_ms > 0 ? duration_ms : 250);
    touch_send(inj, 0, x2, y2, 2);
    return 0;
}

int rd_input_touch_drag(rd_input_injector *inj, int x1, int y1, int x2, int y2, int duration_ms) {
    /* Drag is a swipe that holds after arriving briefly */
    if (rd_input_touch_swipe(inj, x1, y1, x2, y2, duration_ms) != 0) return -1;
    return 0;
}

int rd_input_touch_pinch(rd_input_injector *inj, int cx, int cy,
                         int start_distance, int end_distance, int duration_ms) {
    if (!inj || !touch_ensure_init(inj)) return -1;
    int steps = duration_ms / 15;
    if (steps < 1) steps = 1;
    if (steps > 120) steps = 120;

    /* Two fingers start at (cx - d, cy) and (cx + d, cy) */
    int d0 = start_distance / 2;
    int d1 = end_distance / 2;

    touch_send(inj, 0, cx - d0, cy, 0);
    touch_send(inj, 1, cx + d0, cy, 0);

    for (int i = 1; i <= steps; i++) {
        int d = d0 + (d1 - d0) * i / steps;
        touch_send(inj, 0, cx - d, cy, 1);
        touch_send(inj, 1, cx + d, cy, 1);
        Sleep((DWORD)(duration_ms / steps));
    }

    touch_send(inj, 0, cx - d1, cy, 2);
    touch_send(inj, 1, cx + d1, cy, 2);
    return 0;
}

rd_key_code rd_key_from_vk(int vk) {
    return vk_to_key((WORD)vk);
}

int rd_key_to_vk(rd_key_code key) {
    return key_to_vk(key);
}

const char *rd_key_name(rd_key_code key) {
    static const char *names[] = {
        [RD_KEY_BACKSPACE] = "Backspace",
        [RD_KEY_TAB] = "Tab",
        [RD_KEY_ENTER] = "Enter",
        [RD_KEY_SHIFT] = "Shift",
        [RD_KEY_CTRL] = "Ctrl",
        [RD_KEY_ALT] = "Alt",
        [RD_KEY_PAUSE] = "Pause",
        [RD_KEY_CAPSLOCK] = "CapsLock",
        [RD_KEY_ESCAPE] = "Escape",
        [RD_KEY_SPACE] = "Space",
        [RD_KEY_PAGE_UP] = "PageUp",
        [RD_KEY_PAGE_DOWN] = "PageDown",
        [RD_KEY_END] = "End",
        [RD_KEY_HOME] = "Home",
        [RD_KEY_LEFT] = "Left",
        [RD_KEY_UP] = "Up",
        [RD_KEY_RIGHT] = "Right",
        [RD_KEY_DOWN] = "Down",
        [RD_KEY_PRINT_SCREEN] = "PrintScreen",
        [RD_KEY_INSERT] = "Insert",
        [RD_KEY_DELETE] = "Delete",
        [RD_KEY_LWIN] = "LWin",
        [RD_KEY_RWIN] = "RWin",
        [RD_KEY_APPS] = "Apps",
        [RD_KEY_NUMLOCK] = "NumLock",
        [RD_KEY_SCROLL] = "ScrollLock",
    };

    if (key >= RD_KEY_0 && key <= RD_KEY_9) {
        static char buf[2] = "0";
        buf[0] = '0' + (key - RD_KEY_0);
        return buf;
    }
    if (key >= RD_KEY_A && key <= RD_KEY_Z) {
        static char buf[2] = "A";
        buf[0] = 'A' + (key - RD_KEY_A);
        return buf;
    }
    if (key >= RD_KEY_F1 && key <= RD_KEY_F12) {
        static char buf[4];
        snprintf(buf, sizeof(buf), "F%d", key - RD_KEY_F1 + 1);
        return buf;
    }
    if (key >= RD_KEY_NUMPAD0 && key <= RD_KEY_NUMPAD9) {
        static char buf[8];
        snprintf(buf, sizeof(buf), "Num%d", key - RD_KEY_NUMPAD0);
        return buf;
    }

    if (key < (int)(sizeof(names) / sizeof(names[0])) && names[key]) {
        return names[key];
    }
    return "Unknown";
}

#else  /* Non-Windows stub */

struct rd_input_injector { int dummy; };

rd_input_injector *rd_input_create(const rd_input_config *config) { return NULL; }
void rd_input_destroy(rd_input_injector *injector) {}
int rd_input_inject(rd_input_injector *injector, const rd_input_event *event) { return -1; }
int rd_input_inject_batch(rd_input_injector *injector, const rd_input_event *events, size_t count) { return -1; }
int rd_input_mouse_move(rd_input_injector *injector, int x, int y, int absolute) { return -1; }
int rd_input_mouse_button(rd_input_injector *injector, rd_mouse_button button, int down) { return -1; }
int rd_input_mouse_wheel(rd_input_injector *injector, int delta) { return -1; }
int rd_input_key(rd_input_injector *injector, rd_key_code key, int down) { return -1; }
int rd_input_text(rd_input_injector *injector, const char *utf8_text) { return -1; }
int rd_input_key_combo(rd_input_injector *injector, const rd_key_code *keys, size_t count, int down) { return -1; }
int rd_input_get_cursor_pos(int *x, int *y) { return -1; }
int rd_input_set_cursor_pos(int x, int y) { return -1; }
int rd_input_block_local(rd_input_injector *injector, int block) { return -1; }
int rd_input_touch_available(rd_input_injector *injector) { return 0; }
int rd_input_touch(rd_input_injector *injector, int id, int x, int y, int down) { return -1; }
int rd_input_touch_move(rd_input_injector *injector, int id, int x, int y) { return -1; }
int rd_input_touch_up(rd_input_injector *injector, int id) { return -1; }
int rd_input_touch_tap(rd_input_injector *injector, int x, int y) { return -1; }
int rd_input_touch_double_tap(rd_input_injector *injector, int x, int y) { return -1; }
int rd_input_touch_long_press(rd_input_injector *injector, int x, int y, int duration_ms) { return -1; }
int rd_input_touch_swipe(rd_input_injector *injector, int x1, int y1, int x2, int y2, int duration_ms) { return -1; }
int rd_input_touch_drag(rd_input_injector *injector, int x1, int y1, int x2, int y2, int duration_ms) { return -1; }
int rd_input_touch_pinch(rd_input_injector *injector, int cx, int cy, int start_distance, int end_distance, int duration_ms) { return -1; }
rd_key_code rd_key_from_vk(int vk) { return RD_KEY_UNKNOWN; }
int rd_key_to_vk(rd_key_code key) { return 0; }
const char *rd_key_name(rd_key_code key) { return "Unknown"; }

#endif
