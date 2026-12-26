#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "rd_ui.h"
#include "rd_session.h"
#include <shellapi.h>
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
    unsigned access;
    int mouse_buttons;
    int busy;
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
    config->fps_limit = 20;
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
    if (!ui->hwnd) { rd_ui_destroy(ui); return NULL; }
    ui_create_toolbar(ui);
    ui_create_statusbar(ui);
    ui_create_connection_bar(ui);
    ui_create_video_area(ui);
    ui_layout(ui);
    ui_update_toolbar(ui);
    ui_update_statusbar(ui);
    ui_load_connections(ui);
    ui_layout(ui);
    ui_apply_theme(ui);

    return ui;
}

/* Destroy UI */
void rd_ui_destroy(rd_ui *ui) {
    if (!ui) return;
    DeleteCriticalSection(&ui->frame_lock);
    free(ui->frame_buffer);
    if (ui->frame_bitmap) DeleteObject(ui->frame_bitmap);
    free(ui->connections);
    if (IsWindow(ui->hwnd)) DestroyWindow(ui->hwnd);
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
    while (ui->running && GetMessage(&msg, NULL, 0, 0)>0) {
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
void rd_ui_status(rd_ui *ui, const wchar_t *message) {
    if (ui) SendMessageW(ui->hwnd_statusbar,SB_SETTEXTW,RD_UI_STATUS_CONNECTION,(LPARAM)message);
}

void rd_ui_ping(rd_ui *ui, unsigned latency) {
    wchar_t text[32];
    swprintf(text,32,L"%u мс",latency);
    SendMessageW(ui->hwnd_statusbar,SB_SETTEXTW,RD_UI_STATUS_LATENCY,(LPARAM)text);
}

void rd_ui_set_access(rd_ui *ui, unsigned mode) {
    ui->access=mode;
    ui_update_toolbar(ui);
    rd_ui_status(ui, mode & RD_ACCESS_CONTROL ? L"Управление включено" : L"Только просмотр");
}

void rd_ui_set_state(rd_ui *ui, rd_ui_state state, const char *message) {
    if (!ui) return;
    ui->state=state;
    if (state!=RD_UI_STATE_CONNECTED) {
        ui->access=0;
        ui->has_new_frame=0;
        if (ui->frame_bitmap) DeleteObject(ui->frame_bitmap);
        ui->frame_bitmap=NULL;
        ui->frame_width=ui->frame_height=0;
        ui->fps_counter=0;
        ui->fps_last_time=GetTickCount64();
        ui_update_statusbar(ui);
        InvalidateRect(ui->hwnd_video,NULL,FALSE);
    }
    wchar_t text[256]={0};
    if (message) MultiByteToWideChar(CP_UTF8,0,message,-1,text,256);
    rd_ui_status(ui,text);
    ui_update_toolbar(ui);
    ui_layout(ui);
    if (ui->callbacks.on_status_change)
        ui->callbacks.on_status_change(state,message,ui->callbacks.user_data);
}

void rd_ui_connect_prompt(rd_ui *ui, const char *host, uint16_t port) {
    rd_connection_info info={.port=port ? port : 21117};
    if (host) snprintf(info.host,sizeof(info.host),"%s",host);
    if (rd_ui_show_connection_dialog(ui,&info)==IDOK && ui->callbacks.on_connect) {
        ui->callbacks.on_connect(info.host,info.port,&info,ui->callbacks.user_data);
    }
    SecureZeroMemory(info.code,sizeof(info.code));
}

static void launch_host(HWND owner) {
    wchar_t file[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,file,MAX_PATH);
    if (!n || n>=MAX_PATH) return;
    wchar_t *name=wcsrchr(file,L'\\');
    if (!name || name-file+14>=MAX_PATH) return;
    wcscpy(name+1,L"rd-host.exe");
    if ((INT_PTR)ShellExecuteW(owner,L"open",file,L"--server",NULL,SW_SHOWNORMAL)<=32)
        MessageBoxW(owner,L"Не найден rd-host.exe рядом с клиентом.",L"Remote Desktop",MB_ICONERROR);
}

/* Update frame from decoder thread */
void rd_ui_update_frame(rd_ui *ui, const rd_frame_info *info, const void *data) {
    if (!ui || !info || !data) return;

    EnterCriticalSection(&ui->frame_lock);

    /* Resize buffer if needed */
    size_t required = (size_t)info->width * info->height * 4;
    if (!required || info->data_size!=required || info->stride!=info->width*4) {
        LeaveCriticalSection(&ui->frame_lock);
        return;
    }
    if (ui->frame_buffer_size < required) {
        void *larger=realloc(ui->frame_buffer,required);
        if (!larger) { LeaveCriticalSection(&ui->frame_lock); return; }
        ui->frame_buffer=larger;
        ui->frame_buffer_size = required;
    }

    if (ui->frame_buffer) {
        memcpy(ui->frame_buffer, data, required);
        ui->frame_info = *info;
        ui->has_new_frame = 1;

        /* Trigger repaint */
        InvalidateRect(ui->hwnd_video,NULL,FALSE);
    }

    LeaveCriticalSection(&ui->frame_lock);

    /* Update FPS counter */
    uint64_t now=GetTickCount64();
    ui->fps_counter++;
    if (now - ui->fps_last_time >= 1000) {
        ui->current_fps = ui->fps_counter * 1000.0 / (now - ui->fps_last_time);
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
    if (count>0) memcpy(connections, ui->connections, count * sizeof(rd_connection_info));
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
            if (wparam == 1 && ui && !ui->busy && ui->callbacks.on_tick) {
                ui->busy=1;
                ui->callbacks.on_tick(ui->callbacks.user_data);
                ui->busy=0;
            }
            return 0;
        }
        case RD_UI_FRAME_READY:
            return ui && ui->state==RD_UI_STATE_CONNECTED && ui->frame_bitmap!=NULL;

        case WM_GETMINMAXINFO:
            ((MINMAXINFO *)lparam)->ptMinTrackSize=(POINT){820,480};
            return 0;
        case WM_SIZE: {
            if (ui) ui_layout(ui);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wparam);
            switch (id) {
                case RD_UI_BTN_CONNECT: rd_ui_connect_prompt(ui,NULL,0); break;
                case RD_UI_BTN_SHARE: launch_host(hwnd); break;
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
                case RD_UI_BTN_SETTINGS:
                    ui->busy=1;
                    if (rd_ui_show_settings_dialog(ui,&ui->config)==IDOK) {
                        ui_layout(ui);
                        if (ui->callbacks.on_settings_changed)
                            ui->callbacks.on_settings_changed(&ui->config,ui->callbacks.user_data);
                    }
                    ui->busy=0;
                    break;
                case RD_UI_BTN_CHAT:
                case RD_UI_BTN_CLIPBOARD:
                case RD_UI_BTN_FILE_XFER:
                case RD_UI_BTN_AI:
                    ui->busy=1;
                    if (ui->callbacks.on_action) ui->callbacks.on_action(id,ui->callbacks.user_data);
                    ui->busy=0;
                    break;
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
                        rd_ui_connect_prompt(ui,conn->host,conn->port);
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
static LRESULT CALLBACK video_wnd_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    rd_ui *ui=(rd_ui*)GetWindowLongPtrW(GetParent(hwnd),GWLP_USERDATA);
    if (!ui) return DefWindowProcW(hwnd,msg,w,l);
    if (msg==WM_PAINT) { ui_paint_video(hwnd,ui); return 0; }
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_LBUTTONDOWN && ui->state!=RD_UI_STATE_CONNECTED) {
        if (ui->state==RD_UI_STATE_DISCONNECTED || ui->state==RD_UI_STATE_ERROR)
            rd_ui_connect_prompt(ui,NULL,0);
        return 0;
    }
    if (msg==WM_KILLFOCUS || (msg==WM_CAPTURECHANGED && ui->mouse_buttons)) {
        ui->mouse_buttons=0;
        if (ui->callbacks.on_action && ui->state==RD_UI_STATE_CONNECTED)
            ui->callbacks.on_action(RD_UI_RELEASE,ui->callbacks.user_data);
    }
    if (msg==WM_KEYDOWN && w==VK_F11) {
        SendMessageW(ui->hwnd,WM_COMMAND,RD_UI_BTN_FULLSCREEN,0);
        return 0;
    }
    if (msg==WM_SYSKEYDOWN && w==VK_F4) return DefWindowProcW(hwnd,msg,w,l);
    if (!ui->callbacks.on_input || !(ui->access & RD_ACCESS_CONTROL) ||
        ui->state!=RD_UI_STATE_CONNECTED || !ui->frame_bitmap)
        return DefWindowProcW(hwnd,msg,w,l);
    rd_input_event event={0};
    if (msg>=WM_MOUSEMOVE && msg<=WM_MOUSEWHEEL) {
        RECT rc;
        GetClientRect(hwnd,&rc);
        RECT view=rd_fit(rc.right,rc.bottom,ui->frame_width,ui->frame_height);
        POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if (msg==WM_MOUSEWHEEL) ScreenToClient(hwnd,&pt);
        if (rd_map_pointer(view,pt,&event.data.mouse.x,&event.data.mouse.y,
                           ui->mouse_buttons!=0)) return 0;
        if (msg==WM_MOUSEMOVE) event.type=RD_INPUT_MOUSE_MOVE;
        else if (msg==WM_MOUSEWHEEL) {
            event.type=RD_INPUT_MOUSE_WHEEL;
            event.data.mouse.wheel_delta=GET_WHEEL_DELTA_WPARAM(w);
        } else {
            int btn=(msg-WM_LBUTTONDOWN)/3;
            int up=(msg-WM_LBUTTONDOWN)%3==1;
            event.type=up?RD_INPUT_MOUSE_UP:RD_INPUT_MOUSE_DOWN;
            event.data.mouse.button=(rd_mouse_button)btn;
            if (up) {
                ui->mouse_buttons &= ~(1<<btn);
                if (!ui->mouse_buttons && GetCapture()==hwnd) ReleaseCapture();
            } else {
                ui->mouse_buttons |= 1<<btn;
                SetFocus(hwnd);
                SetCapture(hwnd);
            }
        }
    } else if (msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN || msg==WM_KEYUP || msg==WM_SYSKEYUP) {
        if (w==VK_F11 || !rd_key_to_vk((rd_key_code)w)) return 0;
        event.type=(msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN)?RD_INPUT_KEY_DOWN:RD_INPUT_KEY_UP;
        event.data.key.key=(rd_key_code)w;
        event.data.key.is_extended=!!(l & (1<<24));
    } else return DefWindowProcW(hwnd,msg,w,l);
    ui->callbacks.on_input(&event,ui->callbacks.user_data);
    return 0;
}

static INT_PTR CALLBACK connection_dialog_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        rd_connection_info *info=(rd_connection_info *)l;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,l);
        SetDlgItemTextA(hwnd,1002,info->host);
        SetDlgItemInt(hwnd,1003,info->port,FALSE);
        SendDlgItemMessageW(hwnd,1002,EM_SETLIMITTEXT,253,0);
        SendDlgItemMessageW(hwnd,1003,EM_SETLIMITTEXT,5,0);
        SendDlgItemMessageW(hwnd,1004,EM_SETLIMITTEXT,63,0);
        SetFocus(GetDlgItem(hwnd,info->host[0]?1004:1002));
        return FALSE;
    }
    if (msg==WM_COMMAND) {
        rd_connection_info *i=(rd_connection_info *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
        int id=LOWORD(w);
        if (id==IDOK) {
            char port[16];
            unsigned char key[16];
            char room[9];
            GetDlgItemTextA(hwnd,1002,i->host,sizeof(i->host));
            GetDlgItemTextA(hwnd,1003,port,sizeof(port));
            GetDlgItemTextA(hwnd,1004,i->code,sizeof(i->code));
            int valid=i->host[0] && !strpbrk(i->host," \t\r\n:/\\") &&
                !rd_pair_port(port,&i->port) && !rd_invitation_parse(i->code,room,key);
            SecureZeroMemory(key,sizeof(key));
            if (!valid) {
                MessageBoxW(hwnd,L"Проверьте адрес, порт и одноразовый код.",L"Подключение",MB_ICONWARNING);
                return TRUE;
            }
            i->remember=IsDlgButtonChecked(hwnd,1005)==BST_CHECKED;
            EndDialog(hwnd,IDOK);
            return TRUE;
        }
        if (id==RD_UI_BTN_SHARE) {
            EndDialog(hwnd,IDCANCEL);
            launch_host(GetParent(hwnd));
            return TRUE;
        }
        if (id==IDCANCEL) { EndDialog(hwnd,IDCANCEL); return TRUE; }
    }
    return FALSE;
}

static INT_PTR CALLBACK settings_dialog_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        rd_ui_config *c=(rd_ui_config *)l;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,l);
        CheckDlgButton(hwnd,1002,c->show_statusbar);
        CheckDlgButton(hwnd,1003,c->show_connection_bar);
        CheckDlgButton(hwnd,1004,c->enable_audio);
        SendDlgItemMessageW(hwnd,2001,TBM_SETRANGE,TRUE,MAKELONG(20,95));
        SendDlgItemMessageW(hwnd,2001,TBM_SETPOS,TRUE,c->quality);
        SendDlgItemMessageW(hwnd,2002,TBM_SETRANGE,TRUE,MAKELONG(1,30));
        SendDlgItemMessageW(hwnd,2002,TBM_SETPOS,TRUE,c->fps_limit);
    }
    if (msg==WM_INITDIALOG || msg==WM_HSCROLL) {
        for (int i=1;i<=2;++i)
            SetDlgItemInt(hwnd,2010+i,(UINT)SendDlgItemMessageW(hwnd,2000+i,TBM_GETPOS,0,0),FALSE);
        return TRUE;
    }
    if (msg==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL)) {
        rd_ui_config *c=(rd_ui_config *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
        if (LOWORD(w)==IDOK) {
            c->show_statusbar=IsDlgButtonChecked(hwnd,1002);
            c->show_connection_bar=IsDlgButtonChecked(hwnd,1003);
            c->enable_audio=IsDlgButtonChecked(hwnd,1004);
            c->quality=GetDlgItemInt(hwnd,2011,NULL,FALSE);
            c->fps_limit=GetDlgItemInt(hwnd,2012,NULL,FALSE);
        }
        EndDialog(hwnd,LOWORD(w));
        return TRUE;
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
    ui->hwnd_toolbar=CreateWindowExW(0,TOOLBARCLASSNAMEW,NULL,WS_CHILD|WS_VISIBLE|TBSTYLE_FLAT|
        TBSTYLE_LIST|CCS_TOP,0,0,0,0,ui->hwnd,(HMENU)1000,ui->hinstance,NULL);
    typedef struct {int id; const wchar_t *label;} item;
    static const item items[]={
        {RD_UI_BTN_CONNECT,L"Подключиться"},{RD_UI_BTN_SHARE,L"Мой экран"},
        {RD_UI_BTN_DISCONNECT,L"Отключиться"},{RD_UI_BTN_FULLSCREEN,L"Во весь экран  F11"},
        {RD_UI_BTN_CHAT,L"Сообщение"},{RD_UI_BTN_CLIPBOARD,L"Буфер →"},
        {RD_UI_BTN_FILE_XFER,L"Файл →"},{RD_UI_BTN_AI,L"Codex"},
        {RD_UI_BTN_SETTINGS,L"Параметры"}
    };
    SendMessageW(ui->hwnd_toolbar,TB_BUTTONSTRUCTSIZE,sizeof(TBBUTTON),0);
    SendMessageW(ui->hwnd_toolbar,TB_SETPADDING,0,MAKELONG(18,16));
    for (size_t i=0;i<ARRAYSIZE(items);++i) {
        TBBUTTON b={.iBitmap=I_IMAGENONE,.idCommand=items[i].id,.fsState=TBSTATE_ENABLED,
            .fsStyle=BTNS_AUTOSIZE|BTNS_SHOWTEXT,.iString=(INT_PTR)items[i].label};
        SendMessageW(ui->hwnd_toolbar,TB_ADDBUTTONSW,1,(LPARAM)&b);
    }
    SendMessageW(ui->hwnd_toolbar,TB_AUTOSIZE,0,0);
}

/* Create status bar */
static void ui_create_statusbar(rd_ui *ui) {
    ui->hwnd_statusbar = CreateWindowExW(0, STATUSCLASSNAMEW, NULL,
                                          WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                          0, 0, 0, 0, ui->hwnd, (HMENU)1001, ui->hinstance, NULL);

    int parts[] = {390, 475, 500, 575, -1};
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
    col.pszText = (LPWSTR)L"Компьютер";
    ListView_InsertColumn(ui->hwnd_connection_bar, 0, &col);
    col.cx = 100;
    col.pszText = (LPWSTR)L"Адрес";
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

    ShowWindow(ui->hwnd_statusbar,ui->config.show_statusbar?SW_SHOW:SW_HIDE);
    int history=ui->config.show_connection_bar && ui->connection_count &&
        (ui->state==RD_UI_STATE_DISCONNECTED || ui->state==RD_UI_STATE_ERROR);
    ShowWindow(ui->hwnd_connection_bar,history?SW_SHOW:SW_HIDE);
    if (history && ui->hwnd_connection_bar) {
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
    HWND bar=ui->hwnd_toolbar;
    if (!bar) return;
    BOOL connected=ui->state==RD_UI_STATE_CONNECTED;
    BOOL idle=ui->state==RD_UI_STATE_DISCONNECTED || ui->state==RD_UI_STATE_ERROR;
    SendMessageW(bar,TB_HIDEBUTTON,RD_UI_BTN_CONNECT,!idle);
    SendMessageW(bar,TB_HIDEBUTTON,RD_UI_BTN_SHARE,!idle);
    SendMessageW(bar,TB_HIDEBUTTON,RD_UI_BTN_DISCONNECT,idle);
    for (int id=RD_UI_BTN_CLIPBOARD; id<=RD_UI_BTN_FILE_XFER; ++id) {
        SendMessageW(bar,TB_HIDEBUTTON,id,!connected);
        SendMessageW(bar,TB_ENABLEBUTTON,id,!!(ui->access & RD_ACCESS_EXCHANGE));
    }
    SendMessageW(bar,TB_HIDEBUTTON,RD_UI_BTN_CHAT,!connected);
    SendMessageW(bar,TB_HIDEBUTTON,RD_UI_BTN_AI,!connected);
    SendMessageW(bar,TB_ENABLEBUTTON,RD_UI_BTN_AI,!!(ui->access & RD_ACCESS_AI));
    SendMessageW(bar,TB_HIDEBUTTON,RD_UI_BTN_FULLSCREEN,!connected);
    SendMessageW(bar,TB_AUTOSIZE,0,0);
}

static void ui_update_statusbar(rd_ui *ui) {
    if (!ui->hwnd_statusbar) return;
    rd_ui_status(ui,L"Готов к подключению");
    for (int i=1;i<=4;++i) SendMessageW(ui->hwnd_statusbar,SB_SETTEXTW,i,(LPARAM)L"");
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

        RECT view=rd_fit(width,height,ui->frame_width,ui->frame_height);
        ExcludeClipRect(hdc,view.left,view.top,view.right,view.bottom);
        FillRect(hdc,&rc,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectClipRgn(hdc,NULL);
        SetStretchBltMode(hdc, HALFTONE);
        StretchBlt(hdc, view.left, view.top, view.right-view.left, view.bottom-view.top, memdc, 0, 0, ui->frame_width, ui->frame_height, SRCCOPY);

        SelectObject(memdc, old);
        DeleteDC(memdc);
    } else {
        HBRUSH bg=CreateSolidBrush(RGB(16,28,49));
        FillRect(hdc,&rc,bg);
        DeleteObject(bg);
        int x=width/2, y=height/2;
        HPEN pen=CreatePen(PS_SOLID,5,RGB(56,206,225));
        HGDIOBJ old=SelectObject(hdc,pen);
        HGDIOBJ fill=SelectObject(hdc,GetStockObject(NULL_BRUSH));
        RoundRect(hdc,x-5,y-92,x+45,y-52,14,14);
        HBRUSH blue=CreateSolidBrush(RGB(25,118,241));
        SelectObject(hdc,blue);
        SelectObject(hdc,GetStockObject(NULL_PEN));
        RoundRect(hdc,x-44,y-76,x+21,y-27,14,14);
        SelectObject(hdc,old);
        SelectObject(hdc,fill);
        DeleteObject(blue);
        DeleteObject(pen);
        HFONT title=CreateFontW(-34,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        HFONT sub=CreateFontW(-18,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        HGDIOBJ orig=SelectObject(hdc,title);
        SetTextColor(hdc,RGB(246,250,255));
        SetBkMode(hdc,TRANSPARENT);
        rc.top=y-12;
        DrawTextW(hdc,L"Remote Desktop",-1,&rc,DT_CENTER|DT_SINGLELINE);
        SelectObject(hdc,sub);
        SetTextColor(hdc,RGB(143,194,249));
        rc.top=y+44;
        const wchar_t *tip=ui->state==RD_UI_STATE_CONNECTED?L"Получение изображения…":
            ui->state==RD_UI_STATE_CONNECTING?L"Подключение…":
            ui->state==RD_UI_STATE_AUTHENTICATING?L"Ожидание подтверждения на другом ПК":
            L"Нажмите здесь, чтобы подключиться к компьютеру";
        DrawTextW(hdc,tip,-1,&rc,DT_CENTER|DT_SINGLELINE);
        SelectObject(hdc,orig);
        DeleteObject(title);
        DeleteObject(sub);
    }

    LeaveCriticalSection(&ui->frame_lock);

    EndPaint(hwnd, &ps);
}

/* Convert frame to HBITMAP */
static void ui_convert_frame(rd_ui *ui) {
    if (!ui->frame_buffer) return;

    int w = ui->frame_info.width;
    int h = ui->frame_info.height;
    int stride = ui->frame_info.stride > 0 ? (int)ui->frame_info.stride : w * 4;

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
