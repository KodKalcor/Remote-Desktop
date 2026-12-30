#ifndef RD_DESIGN_H
#define RD_DESIGN_H
#include "rd_session.h"
#include <commctrl.h>

extern int rd_dark;
#define INK (rd_dark?RGB(235,241,252):RGB(23,39,66))
#define MUTED (rd_dark?RGB(164,184,212):RGB(88,105,131))
#define BLUE RGB(24,100,226)
#define BRAND (rd_dark?RGB(123,181,255):BLUE)
#define LINE (rd_dark?RGB(52,70,95):RGB(218,227,240))
#define PAPER (rd_dark?RGB(23,33,49):RGB(255,255,255))
#define SIDE (rd_dark?RGB(15,24,39):RGB(243,247,253))
#define SOFT (rd_dark?RGB(35,59,94):RGB(228,239,255))
#define DANGER (rd_dark?RGB(255,150,155):RGB(197,50,62))
#define GREEN (rd_dark?RGB(57,208,161):RGB(13,139,102))

enum rd_variant { RD_PLAIN, RD_PRIMARY, RD_SECONDARY, RD_DANGER, RD_TAB, RD_SELECTED, RD_QUIET, RD_TINT, RD_DEVICE, RD_NAV, RD_NAV_ACTIVE, RD_ICON, RD_CAPTION };
enum { RD_TITLE_HEIGHT=60, RD_VIEW_TOP=RD_TITLE_HEIGHT+40, RD_CAPTION_WIDTH=46 };
typedef struct rd_paint {
    HWND window;
    PAINTSTRUCT ps;
    HDC dc, screen;
    HBITMAP image,old;
    DWORD *bits;
    int pixels_w,pixels_h;
    int w,h,dpi;
} rd_paint;
int rd_dpi(HWND w);
int rd_px(HWND w,int size);
int rd_units(HWND w,int px);
RECT rd_scaled_rect(int dpi,int x,int y,int width,int height);
HFONT rd_font(HWND w,int size,int weight,int icons);
void rd_place(HWND w,int id,int x,int y,int width,int height);
void rd_begin(rd_paint *p, HWND w);
void rd_end(rd_paint *p);
void rd_box(rd_paint *p,int x,int y,int width,int height,int radius,COLORREF bg,COLORREF edge);
void rd_label(rd_paint *p,int x,int y,int width,int height,const wchar_t *s,int size,int weight,COLORREF color,UINT align);
void rd_glyph(rd_paint *p,int x,int y,int size,wchar_t ch,COLORREF color);
void rd_logo(rd_paint *p,int x,int y,int units);
void rd_preview_remove(const char *id);
uint64_t rd_preview_stamp(const char *id);
int rd_preview_save(const char *id,HBITMAP src);
void *rd_preview_load(const char *id);
void rd_preview_free(void *data);
void rd_preview_paint(rd_paint *p,const void *data);
void rd_device_tile(HWND window,const char *id,int active,uint64_t last,int preview);
void rd_brand_window(HWND w);
void rd_update_palette(HWND w);
void rd_read_palette(void);
void rd_style(HWND w,enum rd_variant style,wchar_t icon,COLORREF base);
HWND rd_button(HWND w,int id,const wchar_t *title,enum rd_variant style,wchar_t icon);
void rd_textfont(HWND w,int size,int weight);
void rd_edit(HWND w,const wchar_t *hint,int limit);
void rd_field(rd_paint *p,int id,int x,int y,int width,int height);
INT_PTR rd_colors(UINT msg,WPARAM wp,LPARAM lp,COLORREF bg);
#define RD_SHARING (WM_APP+37)
#define RD_SHARE_WIDTH 324
HWND rd_share_create(HWND parent);
int rd_share_run(int loopback,uint16_t port);
int rd_share_stop(void);
void rd_share_drop(const wchar_t *path);
int rd_share_has_peer(void);
int rd_share_can_configure(void);
int rd_share_change_requests(unsigned previous,unsigned next);
void rd_share_suspend(int pause);
void rd_share_preferences(int record,int cursor);
void rd_share_options(int loopback,int outgoing);
int rd_share_is_self(const char *id);
#endif
