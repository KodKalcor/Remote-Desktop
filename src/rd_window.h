#ifndef RD_WINDOW_H
#define RD_WINDOW_H
#include "rd_ui.h"
#include "rd_design.h"

struct rd_ui {
    rd_ui_config config;
    rd_ui_callbacks callbacks;
    HWND hwnd;
    HWND hwnd_video,share,password_prompt;
    HWND settings;
    int settings_page,settings_pending;
    HINSTANCE hinstance;
    int tab,sharing,page,rows,visible[9],show_code,editing,files_only;
    int visible_count,searching,recording;
    int mode,board;
    wchar_t notice[256],target[270];
    WINDOWPLACEMENT saved_window;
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
    uint64_t media_bytes;
    int current_latency;
    int mouse_mode;  /* 0 = relative, 1 = absolute */
    unsigned access;
    int mouse_buttons;
    int busy;
    HWND caption_hot;
    int caption_down;
    CRITICAL_SECTION frame_lock;
    uint8_t *frame_buffer;
    size_t frame_buffer_size;
    rd_frame_info frame_info;
    int has_new_frame;
};


enum {
    H_ADDRESS=3001,H_CODE=3003,H_REMEMBER,H_EYE,H_PASTE,H_FILES,H_RECENT,H_STARS,H_BOOK,
    H_FILTER,H_ADD,H_BACK,H_NEXT,H_NEW,H_PASSWORD,H_LAST,H_ITEM=3100,H_MORE=3200,H_HOST=3300
};
enum { H_MINIMIZE=3500, H_MAXIMIZE, H_CLOSE };
void rd_caption_init(rd_ui *u,HWND tips);
void rd_caption_layout(rd_ui *u,int width);
bool rd_caption_message(rd_ui *u,UINT msg,WPARAM wp,LPARAM lp,LRESULT *result);
void rd_home_init(rd_ui *ui);
void rd_home_layout(rd_ui *ui,int w,int h);
int rd_home_command(rd_ui *ui,int id,int event);
void rd_home_paint(rd_ui *ui,rd_paint *p);
void rd_home_prefill(rd_ui *ui,const char *address,uint16_t port);
void rd_home_refresh(rd_ui *ui);
enum rd_edit_contact { RD_CONTACT_ADD, RD_CONTACT_REMOVE, RD_CONTACT_NAME, RD_CONTACT_FAVORITE, RD_CONTACT_GROUP };
int rd_contact_change(rd_ui *ui,const rd_connection_info *info,enum rd_edit_contact change);
enum { RD_TAB_ATTACH=WM_APP+200,RD_TAB_DETACH,RD_TAB_SWITCH,RD_TAB_FOCUS,RD_TAB_REFRESH,RD_TAB_BOOK,RD_TAB_FULLSCREEN };
HWND rd_tabs_parent(void);
void rd_tabs_init(rd_ui *u);
void rd_tabs_attach(HWND frame,HWND child);
void rd_tabs_destroy(HWND w);
void rd_tabs_detach(HWND frame,HWND child);
void rd_tabs_changed(rd_ui *u);
HWND rd_tabs_surface(HWND frame);
void rd_tabs_layout(rd_ui *u,int width);
void rd_tabs_paint(rd_ui *u,rd_paint *p);
int rd_tabs_hit(HWND surface,int x,int y,int width);
void rd_tabs_new(rd_ui *u);
int rd_tabs_busy(HWND frame);
int rd_tabs_online(HWND w,const char *id);
int rd_tabs_close_current(HWND w);
void rd_tabs_activate(HWND frame,HWND target);
void rd_tabs_resize(HWND frame);
int rd_tabs_click(rd_ui *u,int x,int y,int width);
void rd_tabs_reload(HWND w);
enum { RD_SETTINGS_TAB=3400, RD_SETTINGS_BODY=3401 };
static inline int rd_settings_visible(const rd_ui *u){
    return u->settings && (GetWindowLongPtrW(u->settings,GWL_STYLE)&WS_VISIBLE);
}
int rd_settings_route(rd_ui *u,MSG *msg);
void rd_settings_layout(rd_ui *u,int width,int height);
void rd_settings_return(rd_ui *u,int apply);
void rd_settings_toggle(rd_ui *u);
#endif
