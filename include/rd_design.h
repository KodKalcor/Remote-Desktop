#ifndef RD_DESIGN_H
#define RD_DESIGN_H
#include "rd_session.h"
#include <commctrl.h>

#define INK RGB(23,39,66)
#define MUTED RGB(88,105,131)
#define BRAND RGB(24,100,226)
#define LINE RGB(218,227,240)
#define PAPER RGB(255,255,255)
#define SIDE RGB(243,247,253)
#define SOFT RGB(228,239,255)
#define DANGER RGB(197,50,62)
#define GREEN RGB(13,139,102)

enum rd_variant { RD_PLAIN, RD_PRIMARY, RD_SECONDARY, RD_DANGER, RD_TAB, RD_SELECTED, RD_QUIET, RD_TINT };
typedef struct rd_paint {
    HWND window;
    PAINTSTRUCT ps;
    HDC dc, screen;
    HBITMAP image,old;
    int w,h,dpi;
} rd_paint;
int rd_dpi(HWND w);
int rd_px(HWND w,int size);
int rd_units(HWND w,int px);
HFONT rd_font(HWND w,int size,int weight,int icons);
void rd_place(HWND w,int id,int x,int y,int width,int height);
void rd_begin(rd_paint *p, HWND w);
void rd_end(rd_paint *p);
void rd_box(rd_paint *p,int x,int y,int width,int height,int radius,COLORREF bg,COLORREF edge);
void rd_label(rd_paint *p,int x,int y,int width,int height,const wchar_t *s,int size,int weight,COLORREF color,UINT align);
void rd_glyph(rd_paint *p,int x,int y,int size,wchar_t ch,COLORREF color);
void rd_logo(rd_paint *p,int x,int y);
void rd_brand_window(HWND w);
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
#endif
