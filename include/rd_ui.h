#ifndef RD_UI_H
#define RD_UI_H

#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#endif

#include "rd_screen.h"
#include "rd_transport.h"
#include "rd_auth.h"
#include "rd_input.h"
#include "rd_encode.h"

/* UI message types */
#define RD_UI_MSG_BASE (WM_USER + 100)
#define RD_UI_CONNECT_REQUEST    (RD_UI_MSG_BASE + 1)
#define RD_UI_DISCONNECT_REQUEST (RD_UI_MSG_BASE + 2)
#define RD_UI_FRAME_READY        (RD_UI_MSG_BASE + 3)
#define RD_UI_CONNECTION_STATUS  (RD_UI_MSG_BASE + 4)
#define RD_UI_ERROR              (RD_UI_MSG_BASE + 5)
#define RD_UI_STATS_UPDATE       (RD_UI_MSG_BASE + 6)
#define RD_UI_LATENCY            (RD_UI_MSG_BASE + 7)
#define RD_UI_FRAME_WIDTH        (RD_UI_MSG_BASE + 8)

/* Connection info for UI */
typedef struct rd_connection_info {
    char id[64];
    char name[128];
    char group[64];
    char host[256];
    uint16_t port;
    rd_auth_method auth_method;
    int login_method;
    char code[193]; /* transient, never stored */
    int auto_connect;
    int remember;
    uint64_t last_connected;
    int favorite;
    int files_only;
} rd_connection_info;

/* UI state */
typedef enum rd_ui_state {
    RD_UI_STATE_DISCONNECTED = 0,
    RD_UI_STATE_CONNECTING,
    RD_UI_STATE_AUTHENTICATING,
    RD_UI_STATE_CONNECTED,
    RD_UI_STATE_ERROR
} rd_ui_state;

/* UI configuration */
typedef struct rd_ui_config {
    int width;
    int height;
    int fullscreen;
    int show_toolbar;
    int show_statusbar;
    int show_connection_bar;
    int quality;              /* 0-100 */
    int fps_limit;
    int enable_audio;
    int enable_clipboard;
    int enable_file_transfer;
    char theme[32];           /* "dark", "light", "system" */
    int dark;
    int dpi_aware;
    int remember_window_pos;
    int compact_book,automatic_in,automatic_out,show_cursor,per_device;
    int show_previews,original_size,start_fullscreen,volume,prefer_downloads,accept_print;
} rd_ui_config;

/* UI callbacks */
typedef struct rd_ui_callbacks {
    void (*on_connect)(const char *host, uint16_t port, const rd_connection_info *info, void *user_data);
    void (*on_disconnect)(void *user_data);
    void (*on_drop)(const wchar_t *path,void *user_data);
    void (*on_action)(int id, void *user_data);
    void (*on_frame)(const rd_frame_info *info, const void *data, void *user_data);
    void (*on_input)(const rd_input_event *event, void *user_data);
    void (*on_status_change)(rd_ui_state state, const char *message, void *user_data);
    void (*on_error)(int code, const char *message, void *user_data);
    void (*on_settings_changed)(const rd_ui_config *config, void *user_data);
    void (*on_tick)(void *user_data);   /* Periodic callback from the UI message loop */
    void *user_data;
} rd_ui_callbacks;

/* UI context */
typedef struct rd_ui rd_ui;

/* Create UI */
rd_ui *rd_ui_create(const rd_ui_config *config, const rd_ui_callbacks *callbacks);

/* Destroy UI */
void rd_ui_destroy(rd_ui *ui);

/* Run UI message loop (blocking) */
int rd_ui_run(rd_ui *ui);

/* Request UI to stop */
void rd_ui_stop(rd_ui *ui);
int rd_tabs_configure(HWND owner,int loopback);
void rd_ui_video_bytes(rd_ui *ui,uint32_t bytes);

/* Get UI window handle */
HWND rd_ui_get_window(rd_ui *ui);

/* Set connection state */
void rd_ui_set_state(rd_ui *ui, rd_ui_state state, const char *message);
void rd_ui_set_access(rd_ui *ui, unsigned mode);
void rd_ui_status(rd_ui *ui, const wchar_t *message);
void rd_ui_ping(rd_ui *ui, unsigned latency);
void rd_ui_recording(rd_ui *ui,int active);
void rd_ui_connect_prompt(rd_ui *ui, const char *host, uint16_t port);
int rd_ui_prompt_password(rd_ui *ui,rd_connection_info *info);
void rd_ui_close_password(rd_ui *ui,int accepted);

/* Update frame (called from decoder thread) */
void rd_ui_update_frame(rd_ui *ui, const rd_frame_info *info, const void *data);

/* Show the embedded settings tab. Its draft is committed on Apply. */
int rd_ui_show_settings_dialog(rd_ui *ui, rd_ui_config *config);

/* Add connection to list */
int rd_ui_add_connection(rd_ui *ui, const rd_connection_info *info);

/* Remove connection from list */
int rd_ui_remove_connection(rd_ui *ui, const char *id);

/* Get connection list */
int rd_ui_get_connections(rd_ui *ui, rd_connection_info *connections, int max_count);

/* Save/load settings */
int rd_ui_save_settings(rd_ui *ui, const char *path);
int rd_ui_load_settings(rd_ui *ui, const char *path);

/* Default configuration */
void rd_ui_config_default(rd_ui_config *config);

/* Toolbar button IDs */
#define RD_UI_BTN_CONNECT     1001
#define RD_UI_BTN_DISCONNECT  1002
#define RD_UI_BTN_FULLSCREEN  1003
#define RD_UI_BTN_SETTINGS    1004
#define RD_UI_BTN_CLIPBOARD   1005
#define RD_UI_BTN_FILE_XFER   1006
#define RD_UI_BTN_KEYBOARD    1007
#define RD_UI_BTN_MOUSE_MODE  1008
#define RD_UI_BTN_CHAT        1009
#define RD_UI_BTN_SHARE       1010
#define RD_UI_BTN_AI          1011
#define RD_UI_RELEASE         1012
#define RD_UI_BTN_SNAPSHOT    1013
#define RD_UI_BTN_ZOOM        1014
#define RD_UI_BTN_OFFER       1015
#define RD_UI_BTN_MORE        1016
#define RD_UI_BTN_RECORD      1017
#define RD_UI_BTN_DISPLAY     1018
#define RD_UI_BTN_LOGIN       1019
#define RD_UI_CODEC_BASE      4200
#define RD_UI_PREVIEW         4205
#define RD_UI_DISPLAY_BASE    4100

/* Status bar parts */
#define RD_UI_STATUS_CONNECTION 0
#define RD_UI_STATUS_FPS        1
#define RD_UI_STATUS_BITRATE    2
#define RD_UI_STATUS_LATENCY    3
#define RD_UI_STATUS_RESOLUTION 4

#endif
