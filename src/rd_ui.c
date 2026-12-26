#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "rd_ui.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <wchar.h>
#include <commctrl.h>
#include <windowsx.h>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

#ifdef _WIN32

/* Internal UI structure */
struct rd_ui {
    rd_ui_config config;
    rd_ui_callbacks callbacks;
    HWND hwnd;
    HWND hwnd_toolbar;
    HWND hwnd_statusbar;
    HWND hwnd_connection_bar;
    HWND hwnd_video;
    HWND hwnd_connection_list;
    HINSTANCE hinstance;
    int running;
    rd_ui_state state;
    rd_connection_info *connections;
    int connection_count;
    int connection_capacity;
    HBITMAP frame_bitmap;
    int frame_width;
    int frame_height;
    uint64_t last_frame_time;
    int fps_counter;
    uint64_t fps_last_time;
    double current_fps;
    double current_bitrate;
    int current_latency;
    int mouse_mode;  /* 0 = relative, 1 = absolute */
    int keyboard_grabbed;
    CRITICAL_SECTION frame_lock;
    uint8_t *frame_buffer;
    size_t frame_buffer_size;
    rd_frame_info frame_info;
    int has_new_frame;
};

/* Window class name */
static const wchar_t *UI_CLASS_NAME = L"RemoteDesktopUI";
static const wchar_t *VIDEO_CLASS_NAME = L"RemoteDesktopVideo";

/* Forward declarations */
static LRESULT CALLBACK ui_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
static LRESULT CALLBACK video_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
static INT_PTR CALLBACK connection_dialog_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
static INT_PTR CALLBACK settings_dialog_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

static void ui_create_window(rd_ui *ui);
static void ui_create_toolbar(rd_ui *ui);
static void ui_create_statusbar(rd_ui *ui);
static void ui_create_connection_bar(rd_ui *ui);
static void ui_create_video_area(rd_ui *ui);
static void ui_layout(rd_ui *ui);
static void ui_update_toolbar(rd_ui *ui);
static void ui_update_statusbar(rd_ui *ui);
static void ui_refresh_connection_list(rd_ui *ui);
static void ui_paint_video(HWND hwnd, rd_ui *ui);
static void ui_convert_frame(rd_ui *ui);
static void ui_load_connections(rd_ui *ui);
static void ui_save_connections(rd_ui *ui);
static void ui_apply_theme(rd_ui *ui);
static void ui_set_dpi_awareness(void);
static void ui_enable_dark_mode(HWND hwnd, int enable);

/* Default configuration */
void rd_ui_config_default(rd_ui_config *config) {
    if (!config) return;
    memset(config, 0, sizeof(*config));
    config->width = 1024;
    config->height = 768;
    config->fullscreen = 0;
    config->show_toolbar = 1;
    config->show_statusbar = 1;
    config->show_connection_bar = 1;
    config->quality = 80;
    config->fps_limit = 30;
    config->enable_audio = 0;
    config->enable_clipboard = 1;
    config->enable_file_transfer = 0;
    strcpy(config->theme, "dark");
    config->dpi_aware = 1;
    config->remember_window_pos = 1;
}

/* Create UI */
rd_ui *rd_ui_create(const rd_ui_config *config, const rd_ui_callbacks *callbacks) {
    rd_ui *ui = calloc(1, sizeof(rd_ui));
    if (!ui) return NULL;

    if (config) {
        ui->config = *config;
    } else {
        rd_ui_config_default(&ui->config);
    }

    if (callbacks) {
        ui->callbacks = *callbacks;
    }

    ui->hinstance = GetModuleHandle(NULL);
    ui->state = RD_UI_STATE_DISCONNECTED;
    ui->mouse_mode = 1;
    ui->keyboard_grabbed = 0;
    InitializeCriticalSection(&ui->frame_lock);

    ui_set_dpi_awareness();

    /* Register window classes */
    WNDCLASSEXW wcex = {0};
    wcex.cbSize = sizeof(wcex);
    wcex.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wcex.lpfnWndProc = ui_wnd_proc;
    wcex.hInstance = ui->hinstance;
    wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcex.hbrBackground = CreateSolidBrush(RGB(30, 30, 30));
    wcex.lpszClassName = UI_CLASS_NAME;
    wcex.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wcex.hIconSm = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassExW(&wcex);

    /* Video window class */
    wcex.lpfnWndProc = video_wnd_proc;
    wcex.hbrBackground = CreateSolidBrush(RGB(0, 0, 0));
    wcex.lpszClassName = VIDEO_CLASS_NAME;
    RegisterClassExW(&wcex);

    /* Initialize common controls */
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES};
    InitCommonControlsEx(&icc);

    ui_create_window(ui);
    ui_create_toolbar(ui);
    ui_create_statusbar(ui);
    ui_create_connection_bar(ui);
    ui_create_video_area(ui);
    ui_layout(ui);
    ui_update_toolbar(ui);
    ui_update_statusbar(ui);
    ui_load_connections(ui);
    ui_apply_theme(ui);

    return ui;
}

/* Destroy UI */
void rd_ui_destroy(rd_ui *ui) {
    if (!ui) return;
    ui_save_connections(ui);
    DeleteCriticalSection(&ui->frame_lock);
    free(ui->frame_buffer);
    if (ui->frame_bitmap) DeleteObject(ui->frame_bitmap);
    free(ui->connections);
    if (ui->hwnd) DestroyWindow(ui->hwnd);
    UnregisterClassW(UI_CLASS_NAME, ui->hinstance);
    UnregisterClassW(VIDEO_CLASS_NAME, ui->hinstance);
    free(ui);
}

/* Run UI message loop */
int rd_ui_run(rd_ui *ui) {
    if (!ui) return -1;
    ui->running = 1;

    ShowWindow(ui->hwnd, SW_SHOW);
    UpdateWindow(ui->hwnd);
    SetTimer(ui->hwnd, 1, 20, NULL);

    MSG msg;
    while (ui->running && GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    KillTimer(ui->hwnd, 1);
    return 0;
}

/* Stop UI */
void rd_ui_stop(rd_ui *ui) {
    if (ui) {
        ui->running = 0;
        PostMessage(ui->hwnd, WM_CLOSE, 0, 0);
    }
}

/* Get window handle */
HWND rd_ui_get_window(rd_ui *ui) {
    return ui ? ui->hwnd : NULL;
}

/* Set connection state */
void rd_ui_set_state(rd_ui *ui, rd_ui_state state, const char *message) {
    if (!ui) return;
    ui->state = state;

    const char *state_str = "Disconnected";
    switch (state) {
        case RD_UI_STATE_CONNECTING: state_str = "Connecting..."; break;
        case RD_UI_STATE_AUTHENTICATING: state_str = "Authenticating..."; break;
        case RD_UI_STATE_CONNECTED: state_str = "Connected"; break;
        case RD_UI_STATE_ERROR: state_str = "Error"; break;
    }

    char status[256];
    if (message) {
        snprintf(status, sizeof(status), "%s: %s", state_str, message);
    } else {
        snprintf(status, sizeof(status), "%s", state_str);
    }

    SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_CONNECTION, (LPARAM)status);
    ui_update_toolbar(ui);

    if (ui->callbacks.on_status_change) {
        ui->callbacks.on_status_change(state, status, ui->callbacks.user_data);
    }
}

/* Update frame from decoder thread */
void rd_ui_update_frame(rd_ui *ui, const rd_frame_info *info, const void *data) {
    if (!ui || !info || !data) return;

    EnterCriticalSection(&ui->frame_lock);

    /* Resize buffer if needed */
    size_t required = info->width * info->height * 4;
    if (ui->frame_buffer_size < required) {
        free(ui->frame_buffer);
        ui->frame_buffer = malloc(required);
        ui->frame_buffer_size = required;
    }

    if (ui->frame_buffer) {
        memcpy(ui->frame_buffer, data, required);
        ui->frame_info = *info;
        ui->has_new_frame = 1;

        /* Trigger repaint */
        PostMessage(ui->hwnd_video, WM_PAINT, 0, 0);
    }

    LeaveCriticalSection(&ui->frame_lock);

    /* Update FPS counter */
    uint64_t now = 0;
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    now = counter.QuadPart * 1000000ULL / freq.QuadPart;

    ui->fps_counter++;
    if (now - ui->fps_last_time >= 1000000) {
        ui->current_fps = ui->fps_counter * 1000000.0 / (now - ui->fps_last_time);
        ui->fps_counter = 0;
        ui->fps_last_time = now;

        char fps_str[32];
        snprintf(fps_str, sizeof(fps_str), "FPS: %.1f", ui->current_fps);
        SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_FPS, (LPARAM)fps_str);

        char res_str[64];
        snprintf(res_str, sizeof(res_str), "%dx%d", info->width, info->height);
        SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_RESOLUTION, (LPARAM)res_str);
    }
}

/* Show connection dialog */
int rd_ui_show_connection_dialog(rd_ui *ui, rd_connection_info *info) {
    if (!ui || !info) return -1;
    return DialogBoxParamW(ui->hinstance, MAKEINTRESOURCEW(101), ui->hwnd,
                           connection_dialog_proc, (LPARAM)info);
}

/* Show settings dialog */
int rd_ui_show_settings_dialog(rd_ui *ui, rd_ui_config *config) {
    if (!ui || !config) return -1;
    return DialogBoxParamW(ui->hinstance, MAKEINTRESOURCEW(102), ui->hwnd,
                           settings_dialog_proc, (LPARAM)config);
}

/* Add connection to list */
int rd_ui_add_connection(rd_ui *ui, const rd_connection_info *info) {
    if (!ui || !info) return -1;

    if (ui->connection_count >= ui->connection_capacity) {
        int new_cap = ui->connection_capacity ? ui->connection_capacity * 2 : 16;
        rd_connection_info *new_list = realloc(ui->connections, new_cap * sizeof(rd_connection_info));
        if (!new_list) return -1;
        ui->connections = new_list;
        ui->connection_capacity = new_cap;
    }

    ui->connections[ui->connection_count++] = *info;
    ui_refresh_connection_list(ui);
    ui_save_connections(ui);
    return 0;
}

/* Remove connection from list */
int rd_ui_remove_connection(rd_ui *ui, const char *id) {
    if (!ui || !id) return -1;

    for (int i = 0; i < ui->connection_count; i++) {
        if (strcmp(ui->connections[i].id, id) == 0) {
            memmove(&ui->connections[i], &ui->connections[i + 1],
                    (ui->connection_count - i - 1) * sizeof(rd_connection_info));
            ui->connection_count--;
            ui_refresh_connection_list(ui);
            ui_save_connections(ui);
            return 0;
        }
    }
    return -1;
}

/* Get connection list */
int rd_ui_get_connections(rd_ui *ui, rd_connection_info *connections, int max_count) {
    if (!ui || !connections) return -1;
    int count = ui->connection_count < max_count ? ui->connection_count : max_count;
    memcpy(connections, ui->connections, count * sizeof(rd_connection_info));
    return count;
}

/* Save/load settings: simple key=value text file */
int rd_ui_save_settings(rd_ui *ui, const char *path) {
    if (!ui || !path) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    const rd_ui_config *c = &ui->config;
    fprintf(f,
            "width=%d\nheight=%d\nfullscreen=%d\n"
            "show_toolbar=%d\nshow_statusbar=%d\nshow_connection_bar=%d\n"
            "quality=%d\nfps_limit=%d\n"
            "enable_audio=%d\nenable_clipboard=%d\nenable_file_transfer=%d\n"
            "theme=%s\ndpi_aware=%d\nremember_window_pos=%d\n",
            c->width, c->height, c->fullscreen ? 1 : 0,
            c->show_toolbar ? 1 : 0, c->show_statusbar ? 1 : 0,
            c->show_connection_bar ? 1 : 0,
            c->quality, c->fps_limit,
            c->enable_audio ? 1 : 0, c->enable_clipboard ? 1 : 0,
            c->enable_file_transfer ? 1 : 0,
            c->theme, c->dpi_aware ? 1 : 0, c->remember_window_pos ? 1 : 0);

    int failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    return failed ? -1 : 0;
}

int rd_ui_load_settings(rd_ui *ui, const char *path) {
    if (!ui || !path) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;

    rd_ui_config *c = &ui->config;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *key = line;
        const char *val = eq + 1;

        if (strcmp(key, "width") == 0) c->width = atoi(val);
        else if (strcmp(key, "height") == 0) c->height = atoi(val);
        else if (strcmp(key, "fullscreen") == 0) c->fullscreen = atoi(val) ? 1 : 0;
        else if (strcmp(key, "show_toolbar") == 0) c->show_toolbar = atoi(val) ? 1 : 0;
        else if (strcmp(key, "show_statusbar") == 0) c->show_statusbar = atoi(val) ? 1 : 0;
        else if (strcmp(key, "show_connection_bar") == 0) c->show_connection_bar = atoi(val) ? 1 : 0;
        else if (strcmp(key, "quality") == 0) c->quality = atoi(val);
        else if (strcmp(key, "fps_limit") == 0) c->fps_limit = atoi(val);
        else if (strcmp(key, "enable_audio") == 0) c->enable_audio = atoi(val) ? 1 : 0;
        else if (strcmp(key, "enable_clipboard") == 0) c->enable_clipboard = atoi(val) ? 1 : 0;
        else if (strcmp(key, "enable_file_transfer") == 0) c->enable_file_transfer = atoi(val) ? 1 : 0;
        else if (strcmp(key, "theme") == 0) {
            strncpy(c->theme, val, sizeof(c->theme) - 1);
            c->theme[sizeof(c->theme) - 1] = '\0';
        } else if (strcmp(key, "dpi_aware") == 0) c->dpi_aware = atoi(val) ? 1 : 0;
        else if (strcmp(key, "remember_window_pos") == 0) c->remember_window_pos = atoi(val) ? 1 : 0;
    }
    fclose(f);

    if (c->width < 320) c->width = 320;
    if (c->height < 240) c->height = 240;
    if (c->quality < 0) c->quality = 0;
    if (c->quality > 100) c->quality = 100;
    if (c->fps_limit < 1) c->fps_limit = 1;

    if (ui->hwnd) {
        ui_apply_theme(ui);
        ui_layout(ui);
        ui_update_toolbar(ui);
    }
    if (ui->callbacks.on_settings_changed) {
        ui->callbacks.on_settings_changed(&ui->config, ui->callbacks.user_data);
    }
    return 0;
}

/* Main window procedure */
static LRESULT CALLBACK ui_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    rd_ui *ui = (rd_ui *)GetWindowLongPtr(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCT *cs = (CREATESTRUCT *)lparam;
            ui = (rd_ui *)cs->lpCreateParams;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)ui);
            ui->hwnd = hwnd;
            return 0;
        }

        case WM_DESTROY: {
            KillTimer(hwnd, 1);
            ui->running = 0;
            PostQuitMessage(0);
            return 0;
        }

        case WM_TIMER: {
            if (wparam == 1 && ui && ui->callbacks.on_tick) {
                ui->callbacks.on_tick(ui->callbacks.user_data);
            }
            return 0;
        }

        case WM_SIZE: {
            ui_layout(ui);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wparam);
            switch (id) {
                case RD_UI_BTN_CONNECT: {
                    rd_connection_info info = {0};
                    if (rd_ui_show_connection_dialog(ui, &info) == IDOK) {
                        if (ui->callbacks.on_connect) {
                            ui->callbacks.on_connect(info.host, info.port, &info, ui->callbacks.user_data);
                        }
                    }
                    break;
                }
                case RD_UI_BTN_DISCONNECT: {
                    if (ui->callbacks.on_disconnect) {
                        ui->callbacks.on_disconnect(ui->callbacks.user_data);
                    }
                    break;
                }
                case RD_UI_BTN_FULLSCREEN: {
                    ui->config.fullscreen = !ui->config.fullscreen;
                    if (ui->config.fullscreen) {
                        SetWindowLong(ui->hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
                        ShowWindow(ui->hwnd, SW_MAXIMIZE);
                    } else {
                        SetWindowLong(ui->hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
                        SetWindowPos(ui->hwnd, NULL, 0, 0, ui->config.width, ui->config.height,
                                     SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
                        ShowWindow(ui->hwnd, SW_RESTORE);
                    }
                    ui_layout(ui);
                    break;
                }
                case RD_UI_BTN_SETTINGS: {
                    rd_ui_show_settings_dialog(ui, &ui->config);
                    break;
                }
                case RD_UI_BTN_CLIPBOARD: {
                    /* Toggle clipboard sync */
                    break;
                }
                case RD_UI_BTN_KEYBOARD: {
                    ui->keyboard_grabbed = !ui->keyboard_grabbed;
                    ui_update_toolbar(ui);
                    break;
                }
                case RD_UI_BTN_MOUSE_MODE: {
                    ui->mouse_mode = !ui->mouse_mode;
                    ui_update_toolbar(ui);
                    break;
                }
            }
            return 0;
        }

        case WM_NOTIFY: {
            LPNMHDR nmhdr = (LPNMHDR)lparam;
            if (nmhdr->hwndFrom == ui->hwnd_connection_list && nmhdr->code == NM_DBLCLK) {
                LPNMITEMACTIVATE nmia = (LPNMITEMACTIVATE)lparam;
                if (nmia->iItem >= 0 && nmia->iItem < ui->connection_count) {
                    rd_connection_info *conn = &ui->connections[nmia->iItem];
                    if (ui->callbacks.on_connect) {
                        ui->callbacks.on_connect(conn->host, conn->port, conn, ui->callbacks.user_data);
                    }
                }
            }
            return 0;
        }

        case WM_DPICHANGED: {
            /* Handle DPI change */
            RECT *rect = (RECT *)lparam;
            SetWindowPos(ui->hwnd, NULL, rect->left, rect->top,
                         rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
    }

    return DefWindowProc(hwnd, msg, wparam, lparam);
}

/* Video window procedure */
static LRESULT CALLBACK video_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    rd_ui *ui = (rd_ui *)GetWindowLongPtr(GetParent(hwnd), GWLP_USERDATA);

    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            ui_paint_video(hwnd, ui);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND: {
            return 1;  /* We handle background in WM_PAINT */
        }

        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MOUSEWHEEL:
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_CHAR: {
            /* Forward input events to callback */
            if (ui->callbacks.on_input && ui->state == RD_UI_STATE_CONNECTED) {
                /* Convert Windows messages to rd_input_event */
                rd_input_event event = {0};
                LARGE_INTEGER freq, counter;
                QueryPerformanceFrequency(&freq);
                QueryPerformanceCounter(&counter);
                event.timestamp_us = counter.QuadPart * 1000000ULL / freq.QuadPart;

                if (msg >= WM_MOUSEMOVE && msg <= WM_MOUSEWHEEL) {
                    event.type = RD_INPUT_MOUSE_MOVE;
                    POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                    ClientToScreen(hwnd, &pt);
                    event.data.mouse.x = pt.x;
                    event.data.mouse.y = pt.y;
                    event.data.mouse.flags = 1;  /* absolute */

                    if (msg == WM_LBUTTONDOWN) event.type = RD_INPUT_MOUSE_DOWN, event.data.mouse.button = RD_MOUSE_LEFT;
                    else if (msg == WM_LBUTTONUP) event.type = RD_INPUT_MOUSE_UP, event.data.mouse.button = RD_MOUSE_LEFT;
                    else if (msg == WM_RBUTTONDOWN) event.type = RD_INPUT_MOUSE_DOWN, event.data.mouse.button = RD_MOUSE_RIGHT;
                    else if (msg == WM_RBUTTONUP) event.type = RD_INPUT_MOUSE_UP, event.data.mouse.button = RD_MOUSE_RIGHT;
                    else if (msg == WM_MBUTTONDOWN) event.type = RD_INPUT_MOUSE_DOWN, event.data.mouse.button = RD_MOUSE_MIDDLE;
                    else if (msg == WM_MBUTTONUP) event.type = RD_INPUT_MOUSE_UP, event.data.mouse.button = RD_MOUSE_MIDDLE;
                    else if (msg == WM_MOUSEWHEEL) {
                        event.type = RD_INPUT_MOUSE_WHEEL;
                        event.data.mouse.wheel_delta = GET_WHEEL_DELTA_WPARAM(wparam);
                    }
                } else {
                    event.type = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) ? RD_INPUT_KEY_DOWN : RD_INPUT_KEY_UP;
                    event.data.key.key = (rd_key_code)wparam;
                    event.data.key.scan_code = (HIWORD(lparam) & 0xFF);
                    event.data.key.is_extended = (lparam & (1 << 24)) != 0;
                }

                ui->callbacks.on_input(&event, ui->callbacks.user_data);
            }
            return 0;
        }

        case WM_SETFOCUS: {
            if (ui->config.enable_clipboard) {
                /* Could grab keyboard focus here */
            }
            return 0;
        }
    }

    return DefWindowProc(hwnd, msg, wparam, lparam);
}

/* Center a window over its parent */
static void ui_center_window(HWND hwnd, HWND parent) {
    RECT rc, prc;
    GetWindowRect(hwnd, &rc);
    if (!parent || !GetWindowRect(parent, &prc)) {
        SystemParametersInfo(SPI_GETWORKAREA, 0, &prc, 0);
    }
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    int x = prc.left + ((prc.right - prc.left) - w) / 2;
    int y = prc.top + ((prc.bottom - prc.top) - h) / 2;
    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/* Connection dialog procedure */
static INT_PTR CALLBACK connection_dialog_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    static rd_connection_info *info = NULL;

    switch (msg) {
        case WM_INITDIALOG: {
            info = (rd_connection_info *)lparam;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)info);
            ui_center_window(hwnd, GetParent(hwnd));
            return TRUE;
        }

        case WM_COMMAND: {
            int id = LOWORD(wparam);
            if (id == IDOK) {
                rd_connection_info *i = (rd_connection_info *)GetWindowLongPtr(hwnd, GWLP_USERDATA);
                GetDlgItemTextA(hwnd, 1001, i->name, sizeof(i->name));
                GetDlgItemTextA(hwnd, 1002, i->host, sizeof(i->host));
                i->port = GetDlgItemInt(hwnd, 1003, NULL, FALSE);
                EndDialog(hwnd, IDOK);
                return TRUE;
            } else if (id == IDCANCEL) {
                EndDialog(hwnd, IDCANCEL);
                return TRUE;
            }
            break;
        }
    }
    return FALSE;
}

/* Settings dialog procedure */
static INT_PTR CALLBACK settings_dialog_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    static rd_ui_config *config = NULL;

    switch (msg) {
        case WM_INITDIALOG: {
            config = (rd_ui_config *)lparam;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)config);
            ui_center_window(hwnd, GetParent(hwnd));

            /* Initialize controls */
            CheckDlgButton(hwnd, 1001, config->show_toolbar ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hwnd, 1002, config->show_statusbar ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hwnd, 1003, config->show_connection_bar ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hwnd, 1004, config->enable_clipboard ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hwnd, 1005, config->enable_file_transfer ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hwnd, 1006, config->dpi_aware ? BST_CHECKED : BST_UNCHECKED);

            SendDlgItemMessage(hwnd, 2001, TBM_SETRANGE, TRUE, MAKELONG(1, 100));
            SendDlgItemMessage(hwnd, 2001, TBM_SETPOS, TRUE, config->quality);
            SendDlgItemMessage(hwnd, 2002, TBM_SETRANGE, TRUE, MAKELONG(1, 60));
            SendDlgItemMessage(hwnd, 2002, TBM_SETPOS, TRUE, config->fps_limit);

            return TRUE;
        }

        case WM_COMMAND: {
            int id = LOWORD(wparam);
            if (id == IDOK) {
                rd_ui_config *c = (rd_ui_config *)GetWindowLongPtr(hwnd, GWLP_USERDATA);
                c->show_toolbar = IsDlgButtonChecked(hwnd, 1001) == BST_CHECKED;
                c->show_statusbar = IsDlgButtonChecked(hwnd, 1002) == BST_CHECKED;
                c->show_connection_bar = IsDlgButtonChecked(hwnd, 1003) == BST_CHECKED;
                c->enable_clipboard = IsDlgButtonChecked(hwnd, 1004) == BST_CHECKED;
                c->enable_file_transfer = IsDlgButtonChecked(hwnd, 1005) == BST_CHECKED;
                c->dpi_aware = IsDlgButtonChecked(hwnd, 1006) == BST_CHECKED;
                c->quality = SendDlgItemMessage(hwnd, 2001, TBM_GETPOS, 0, 0);
                c->fps_limit = SendDlgItemMessage(hwnd, 2002, TBM_GETPOS, 0, 0);

                EndDialog(hwnd, IDOK);
                return TRUE;
            } else if (id == IDCANCEL) {
                EndDialog(hwnd, IDCANCEL);
                return TRUE;
            }
            break;
        }

        case WM_HSCROLL: {
            if ((HWND)lparam == GetDlgItem(hwnd, 2001) || (HWND)lparam == GetDlgItem(hwnd, 2002)) {
                /* Update slider labels */
            }
            break;
        }
    }
    return FALSE;
}

/* Create main window */
static void ui_create_window(rd_ui *ui) {
    DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    DWORD ex_style = WS_EX_APPWINDOW;

    ui->hwnd = CreateWindowExW(ex_style, UI_CLASS_NAME, L"Remote Desktop",
                                style, CW_USEDEFAULT, CW_USEDEFAULT,
                                ui->config.width, ui->config.height,
                                NULL, NULL, ui->hinstance, ui);

    ui_enable_dark_mode(ui->hwnd, strcmp(ui->config.theme, "dark") == 0);
}

/* Create toolbar */
static void ui_create_toolbar(rd_ui *ui) {
    ui->hwnd_toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL,
                                        WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_TOP,
                                        0, 0, 0, 0, ui->hwnd, (HMENU)1000, ui->hinstance, NULL);

    /* Add buttons */
    TBBUTTON buttons[] = {
        {0, RD_UI_BTN_CONNECT, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, (INT_PTR)L"Connect"},
        {1, RD_UI_BTN_DISCONNECT, 0, BTNS_BUTTON, {0}, 0, (INT_PTR)L"Disconnect"},
        {0, 0, TBSTATE_ENABLED, BTNS_SEP, {0}, 0, 0},
        {2, RD_UI_BTN_FULLSCREEN, TBSTATE_ENABLED, BTNS_CHECK, {0}, 0, (INT_PTR)L"Fullscreen"},
        {0, 0, TBSTATE_ENABLED, BTNS_SEP, {0}, 0, 0},
        {3, RD_UI_BTN_KEYBOARD, TBSTATE_ENABLED, BTNS_CHECK, {0}, 0, (INT_PTR)L"Grab Keyboard"},
        {4, RD_UI_BTN_MOUSE_MODE, TBSTATE_ENABLED, BTNS_CHECK, {0}, 0, (INT_PTR)L"Relative Mouse"},
        {0, 0, TBSTATE_ENABLED, BTNS_SEP, {0}, 0, 0},
        {5, RD_UI_BTN_SETTINGS, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, (INT_PTR)L"Settings"},
    };

    SendMessage(ui->hwnd_toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessage(ui->hwnd_toolbar, TB_ADDBUTTONS, ARRAYSIZE(buttons), (LPARAM)buttons);
    SendMessage(ui->hwnd_toolbar, TB_AUTOSIZE, 0, 0);
}

/* Create status bar */
static void ui_create_statusbar(rd_ui *ui) {
    ui->hwnd_statusbar = CreateWindowExW(0, STATUSCLASSNAMEW, NULL,
                                          WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                          0, 0, 0, 0, ui->hwnd, (HMENU)1001, ui->hinstance, NULL);

    int parts[] = {150, 250, 350, 450, -1};
    SendMessage(ui->hwnd_statusbar, SB_SETPARTS, ARRAYSIZE(parts), (LPARAM)parts);
}

/* Create connection bar */
static void ui_create_connection_bar(rd_ui *ui) {
    ui->hwnd_connection_bar = CreateWindowExW(0, WC_LISTVIEWW, NULL,
                                               WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                               0, 0, 250, 0, ui->hwnd, (HMENU)1002, ui->hinstance, NULL);

    ListView_SetExtendedListViewStyle(ui->hwnd_connection_bar, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    LVCOLUMNW col = {0};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = 120;
    col.pszText = (LPWSTR)L"Name";
    ListView_InsertColumn(ui->hwnd_connection_bar, 0, &col);
    col.cx = 100;
    col.pszText = (LPWSTR)L"Host";
    ListView_InsertColumn(ui->hwnd_connection_bar, 1, &col);

    ui->hwnd_connection_list = ui->hwnd_connection_bar;
}

/* Create video display area */
static void ui_create_video_area(rd_ui *ui) {
    ui->hwnd_video = CreateWindowExW(0, VIDEO_CLASS_NAME, NULL,
                                      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                      0, 0, 0, 0, ui->hwnd, (HMENU)1003, ui->hinstance, NULL);
}

/* Layout child windows */
static void ui_layout(rd_ui *ui) {
    if (!ui->hwnd) return;

    RECT rc;
    GetClientRect(ui->hwnd, &rc);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;

    int toolbar_h = 0, statusbar_h = 0, connbar_w = 0;

    if (ui->config.show_toolbar && ui->hwnd_toolbar) {
        SendMessage(ui->hwnd_toolbar, TB_AUTOSIZE, 0, 0);
        RECT trc; GetWindowRect(ui->hwnd_toolbar, &trc);
        toolbar_h = trc.bottom - trc.top;
        SetWindowPos(ui->hwnd_toolbar, NULL, 0, 0, width, toolbar_h, SWP_NOZORDER);
    }

    if (ui->config.show_statusbar && ui->hwnd_statusbar) {
        RECT src; GetWindowRect(ui->hwnd_statusbar, &src);
        statusbar_h = src.bottom - src.top;
        SendMessage(ui->hwnd_statusbar, WM_SIZE, 0, 0);
        SetWindowPos(ui->hwnd_statusbar, NULL, 0, height - statusbar_h, width, statusbar_h, SWP_NOZORDER);
    }

    if (ui->config.show_connection_bar && ui->hwnd_connection_bar) {
        connbar_w = 250;
        SetWindowPos(ui->hwnd_connection_bar, NULL, 0, toolbar_h, connbar_w, height - toolbar_h - statusbar_h, SWP_NOZORDER);
    }

    if (ui->hwnd_video) {
        SetWindowPos(ui->hwnd_video, NULL, connbar_w, toolbar_h,
                     width - connbar_w, height - toolbar_h - statusbar_h, SWP_NOZORDER);
    }
}

/* Update toolbar button states */
static void ui_update_toolbar(rd_ui *ui) {
    if (!ui->hwnd_toolbar) return;

    BOOL connected = (ui->state == RD_UI_STATE_CONNECTED);
    SendMessage(ui->hwnd_toolbar, TB_ENABLEBUTTON, RD_UI_BTN_CONNECT, !connected);
    SendMessage(ui->hwnd_toolbar, TB_ENABLEBUTTON, RD_UI_BTN_DISCONNECT, connected);
    SendMessage(ui->hwnd_toolbar, TB_CHECKBUTTON, RD_UI_BTN_FULLSCREEN, ui->config.fullscreen);
    SendMessage(ui->hwnd_toolbar, TB_CHECKBUTTON, RD_UI_BTN_KEYBOARD, ui->keyboard_grabbed);
    SendMessage(ui->hwnd_toolbar, TB_CHECKBUTTON, RD_UI_BTN_MOUSE_MODE, ui->mouse_mode);
}

/* Update status bar */
static void ui_update_statusbar(rd_ui *ui) {
    if (!ui->hwnd_statusbar) return;

    const char *state_str = "Disconnected";
    switch (ui->state) {
        case RD_UI_STATE_CONNECTING: state_str = "Connecting..."; break;
        case RD_UI_STATE_AUTHENTICATING: state_str = "Authenticating..."; break;
        case RD_UI_STATE_CONNECTED: state_str = "Connected"; break;
        case RD_UI_STATE_ERROR: state_str = "Error"; break;
    }
    SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_CONNECTION, (LPARAM)state_str);
    SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_FPS, (LPARAM)"FPS: --");
    SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_BITRATE, (LPARAM)"Bitrate: --");
    SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_LATENCY, (LPARAM)"Latency: --");
    SendMessage(ui->hwnd_statusbar, SB_SETTEXTA, RD_UI_STATUS_RESOLUTION, (LPARAM)"Resolution: --");
}

/* Refresh connection list */
static void ui_refresh_connection_list(rd_ui *ui) {
    if (!ui->hwnd_connection_list) return;

    ListView_DeleteAllItems(ui->hwnd_connection_list);

    for (int i = 0; i < ui->connection_count; i++) {
        LVITEMW item = {0};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = i;
        item.lParam = i;

        wchar_t wname[128], whost[256];
        MultiByteToWideChar(CP_UTF8, 0, ui->connections[i].name, -1, wname, ARRAYSIZE(wname));
        MultiByteToWideChar(CP_UTF8, 0, ui->connections[i].host, -1, whost, ARRAYSIZE(whost));

        item.pszText = wname;
        ListView_InsertItem(ui->hwnd_connection_list, &item);
        ListView_SetItemText(ui->hwnd_connection_list, i, 1, whost);
    }
}

/* Paint video frame */
static void ui_paint_video(HWND hwnd, rd_ui *ui) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT rc;
    GetClientRect(hwnd, &rc);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;

    EnterCriticalSection(&ui->frame_lock);

    if (ui->has_new_frame && ui->frame_buffer) {
        ui_convert_frame(ui);
        ui->has_new_frame = 0;
    }

    if (ui->frame_bitmap) {
        HDC memdc = CreateCompatibleDC(hdc);
        HBITMAP old = SelectObject(memdc, ui->frame_bitmap);

        /* Stretch to fit */
        SetStretchBltMode(hdc, HALFTONE);
        StretchBlt(hdc, 0, 0, width, height, memdc, 0, 0, ui->frame_width, ui->frame_height, SRCCOPY);

        SelectObject(memdc, old);
        DeleteDC(memdc);
    } else {
        /* Draw placeholder */
        HBRUSH brush = CreateSolidBrush(RGB(20, 20, 20));
        FillRect(hdc, &rc, brush);
        DeleteObject(brush);

        SetTextColor(hdc, RGB(128, 128, 128));
        SetBkMode(hdc, TRANSPARENT);
        DrawTextW(hdc, L"Waiting for connection...", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    LeaveCriticalSection(&ui->frame_lock);

    EndPaint(hwnd, &ps);
}

/* Convert frame to HBITMAP */
static void ui_convert_frame(rd_ui *ui) {
    if (!ui->frame_buffer) return;

    int w = ui->frame_info.width;
    int h = ui->frame_info.height;
    int stride = ui->frame_info.stride > 0 ? ui->frame_info.stride : w * 4;

    if (ui->frame_bitmap) {
        if (ui->frame_width != w || ui->frame_height != h) {
            DeleteObject(ui->frame_bitmap);
            ui->frame_bitmap = NULL;
        }
    }

    if (!ui->frame_bitmap) {
        BITMAPINFO bmi = {0};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;  /* Top-down */
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void *bits;
        ui->frame_bitmap = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (ui->frame_bitmap) {
            ui->frame_width = w;
            ui->frame_height = h;
        }
    }

    if (ui->frame_bitmap) {
        BITMAP bm;
        GetObject(ui->frame_bitmap, sizeof(bm), &bm);
        uint8_t *dst = (uint8_t *)bm.bmBits;
        int dst_stride = bm.bmWidthBytes;

        for (int y = 0; y < h; y++) {
            memcpy(dst + y * dst_stride,
                   ui->frame_buffer + y * stride,
                   w * 4);
        }
    }
}

/* Load connections from storage */
/* Build path to the per-user connection store (%APPDATA%\RemoteDesktop\connections.dat).
 * Returns 0 on success, -1 if no writable location is available. */
static int ui_connections_path(wchar_t *path, size_t path_cch) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, (DWORD)(sizeof(appdata) / sizeof(appdata[0])));
    if (n == 0 || n >= sizeof(appdata) / sizeof(appdata[0])) return -1;

    if (_snwprintf(path, path_cch, L"%ls\\RemoteDesktop", appdata) < 0) return -1;
    path[path_cch - 1] = L'\0';
    if (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return -1;

    size_t len = wcslen(path);
    if (len + 16 >= path_cch) return -1;
    wcscat(path, L"\\connections.dat");
    return 0;
}

/* Load saved connections from storage */
static void ui_load_connections(rd_ui *ui) {
    wchar_t path[MAX_PATH];
    if (!ui || ui_connections_path(path, sizeof(path) / sizeof(path[0])) != 0) return;

    FILE *f = _wfopen(path, L"rb");
    if (!f) return;

    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len == 0 || line[0] == '#') continue;

        char *fields[8];
        int count = 0;
        char *p = line;
        while (count < 8) {
            fields[count++] = p;
            char *tab = strchr(p, '\t');
            if (!tab) break;
            *tab = '\0';
            p = tab + 1;
        }
        if (count < 8) continue;

        rd_connection_info info;
        memset(&info, 0, sizeof(info));
        strncpy(info.id, fields[0], sizeof(info.id) - 1);
        strncpy(info.name, fields[1], sizeof(info.name) - 1);
        strncpy(info.host, fields[2], sizeof(info.host) - 1);
        info.port = (uint16_t)strtoul(fields[3], NULL, 10);
        info.auth_method = (rd_auth_method)strtol(fields[4], NULL, 10);
        info.auto_connect = atoi(fields[5]);
        info.remember = atoi(fields[6]);
        info.last_connected = strtoull(fields[7], NULL, 10);

        if (info.id[0] == '\0' || info.host[0] == '\0') continue;

        if (ui->connection_count >= ui->connection_capacity) {
            int new_cap = ui->connection_capacity ? ui->connection_capacity * 2 : 16;
            rd_connection_info *new_list = realloc(ui->connections, new_cap * sizeof(rd_connection_info));
            if (!new_list) break;
            ui->connections = new_list;
            ui->connection_capacity = new_cap;
        }
        ui->connections[ui->connection_count++] = info;
    }
    fclose(f);
    if (ui->hwnd_connection_list) ui_refresh_connection_list(ui);
}

/* Save connections to storage */
static void ui_save_connections(rd_ui *ui) {
    if (!ui) return;
    wchar_t path[MAX_PATH];
    if (ui_connections_path(path, sizeof(path) / sizeof(path[0])) != 0) return;

    FILE *f = _wfopen(path, L"wb");
    if (!f) return;

    for (int i = 0; i < ui->connection_count; i++) {
        const rd_connection_info *c = &ui->connections[i];
        fprintf(f, "%s\t%s\t%s\t%u\t%d\t%d\t%d\t%llu\n",
                c->id, c->name, c->host, (unsigned)c->port,
                (int)c->auth_method, c->auto_connect ? 1 : 0,
                c->remember ? 1 : 0, (unsigned long long)c->last_connected);
    }
    fclose(f);
}

/* Apply theme */
static void ui_apply_theme(rd_ui *ui) {
    if (!ui->hwnd) return;

    int dark = strcmp(ui->config.theme, "dark") == 0;
    ui_enable_dark_mode(ui->hwnd, dark);

    COLORREF bg = dark ? RGB(30, 30, 30) : RGB(240, 240, 240);
    COLORREF fg = dark ? RGB(220, 220, 220) : RGB(30, 30, 30);

    SetClassLongPtr(ui->hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)CreateSolidBrush(bg));
    InvalidateRect(ui->hwnd, NULL, TRUE);
}

/* Set DPI awareness */
static void ui_set_dpi_awareness(void) {
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        typedef HRESULT (WINAPI *SetProcessDpiAwarenessFunc)(int);
        SetProcessDpiAwarenessFunc func = (SetProcessDpiAwarenessFunc)GetProcAddress(shcore, "SetProcessDpiAwareness");
        if (func) func(2);  /* PROCESS_PER_MONITOR_DPI_AWARE */
        FreeLibrary(shcore);
    } else {
        SetProcessDPIAware();
    }
}

/* Enable dark mode */
static void ui_enable_dark_mode(HWND hwnd, int enable) {
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    if (dwmapi) {
        typedef HRESULT (WINAPI *DwmSetWindowAttributeFunc)(HWND, DWORD, LPCVOID, DWORD);
        DwmSetWindowAttributeFunc func = (DwmSetWindowAttributeFunc)GetProcAddress(dwmapi, "DwmSetWindowAttribute");
        if (func) {
            int value = enable ? 1 : 0;
            func(hwnd, 20, &value, sizeof(value));  /* DWMWA_USE_IMMERSIVE_DARK_MODE */
        }
        FreeLibrary(dwmapi);
    }
}

#else  /* Non-Windows stub */

struct rd_ui { int dummy; };

rd_ui *rd_ui_create(const rd_ui_config *config, const rd_ui_callbacks *callbacks) { return NULL; }
void rd_ui_destroy(rd_ui *ui) {}
int rd_ui_run(rd_ui *ui) { return -1; }
void rd_ui_stop(rd_ui *ui) {}
HWND rd_ui_get_window(rd_ui *ui) { return NULL; }
void rd_ui_set_state(rd_ui *ui, rd_ui_state state, const char *message) {}
void rd_ui_update_frame(rd_ui *ui, const rd_frame_info *info, const void *data) {}
int rd_ui_show_connection_dialog(rd_ui *ui, rd_connection_info *info) { return -1; }
int rd_ui_show_settings_dialog(rd_ui *ui, rd_ui_config *config) { return -1; }
int rd_ui_add_connection(rd_ui *ui, const rd_connection_info *info) { return -1; }
int rd_ui_remove_connection(rd_ui *ui, const char *id) { return -1; }
int rd_ui_get_connections(rd_ui *ui, rd_connection_info *connections, int max_count) { return -1; }
int rd_ui_save_settings(rd_ui *ui, const char *path) { return -1; }
int rd_ui_load_settings(rd_ui *ui, const char *path) { return -1; }
void rd_ui_config_default(rd_ui_config *config) {}

#endif