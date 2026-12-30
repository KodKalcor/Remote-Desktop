#include "rd_design.h"
#include <stdlib.h>
#include <wchar.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <math.h>
#include <time.h>
#include <string.h>

int rd_dark;
void rd_read_palette(void) {
    wchar_t path[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"APPDATA",path,MAX_PATH);
    if(n && n<MAX_PATH-35) {
        wcscat(path,L"\\RemoteDesktop\\settings.ini");
        rd_dark=!!GetPrivateProfileIntW(L"desktop",L"dark",0,path);
    }
}
static BOOL CALLBACK update_child(HWND child,LPARAM data) {
    (void)data;
    wchar_t cls[64];
    GetClassNameW(child,cls,64);
    if(!_wcsicmp(cls,L"ComboBox") || !_wcsicmp(cls,L"Edit"))
        SetWindowTheme(child,rd_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    return TRUE;
}
void rd_update_palette(HWND w) {
    DwmSetWindowAttribute(w,20,&rd_dark,sizeof(rd_dark));
    EnumChildWindows(w,update_child,0);
    RedrawWindow(w,NULL,NULL,RDW_ERASE|RDW_INVALIDATE|RDW_ALLCHILDREN);
}

int rd_dpi(HWND w) {
    UINT d=GetDpiForWindow(w);
    return d ? (int)d : 96;
}
int rd_px(HWND w,int size) {return MulDiv(size,rd_dpi(w),96);}
int rd_units(HWND w,int px) {return MulDiv(px,96,rd_dpi(w));}
static HFONT fixed_font(int dpi,int size,int weight,int icons) {
    return CreateFontW(-MulDiv(size,dpi,96),0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,
        CLEARTYPE_QUALITY,0,icons ? L"Segoe MDL2 Assets" : L"Segoe UI");
}
HFONT rd_font(HWND w,int size,int weight,int icons) {
    return fixed_font(rd_dpi(w),size,weight,icons);
}
RECT rd_scaled_rect(int d,int x,int y,int width,int height) {
    return (RECT){MulDiv(x,d,96),MulDiv(y,d,96),MulDiv(x+width,d,96),MulDiv(y+height,d,96)};
}
void rd_place(HWND w,int id,int x,int y,int width,int height) {
    HWND h=id ? GetDlgItem(w,id) : w;
    RECT r=rd_scaled_rect(rd_dpi(w),x,y,width,height);
    SetWindowPos(h,NULL,r.left,r.top,r.right-r.left,r.bottom-r.top,
                 SWP_NOZORDER|SWP_NOACTIVATE);
}
#define PX(v) MulDiv((v),p->dpi,96)
void rd_begin(rd_paint *p, HWND w) {
    RECT r;
    GetClientRect(w,&r);
    p->window=w;
    p->screen=BeginPaint(w,&p->ps);
    p->dpi=rd_dpi(w);
    p->w=MulDiv(r.right,96,p->dpi);
    p->h=MulDiv(r.bottom,96,p->dpi);
    p->dc=CreateCompatibleDC(p->screen);
    p->pixels_w=max(1,r.right);p->pixels_h=max(1,r.bottom);
    BITMAPINFO info={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=p->pixels_w,
        .biHeight=-p->pixels_h,.biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    p->bits=NULL;
    p->image=CreateDIBSection(p->screen,&info,DIB_RGB_COLORS,(void**)&p->bits,NULL,0);
    if(!p->image)p->image=CreateCompatibleBitmap(p->screen,p->pixels_w,p->pixels_h);
    p->old=SelectObject(p->dc,p->image);
    SetBkMode(p->dc,TRANSPARENT);
}
void rd_end(rd_paint *p) {
    BitBlt(p->screen,0,0,p->pixels_w,p->pixels_h,p->dc,0,0,SRCCOPY);
    SelectObject(p->dc,p->old);
    DeleteObject(p->image);
    DeleteDC(p->dc);
    EndPaint(p->window,&p->ps);
}
static DWORD blend(DWORD a,DWORD b,unsigned t) {
    unsigned s=256-t;
    return (((a&0xff00ff)*s+(b&0xff00ff)*t)>>8&0xff00ff)|
           (((a&0x00ff00)*s+(b&0x00ff00)*t)>>8&0x00ff00);
}
static DWORD dib_color(COLORREF c) {return RGB(GetBValue(c),GetGValue(c),GetRValue(c));}
static void curve(rd_paint *p,int x,int y,int right,int bottom,int r,COLORREF fill,COLORREF edge) {
    /* Rasterise only the two curved ends of a scanline. Coordinates and
       coverage are measured in physical pixels, including fractional DPI. */
    DWORD inner=dib_color(fill),outline=dib_color(edge);
    int border=fill==edge?0:max(1,PX(1));
    GdiFlush();
    for(int j=max(y,0);j<min(p->pixels_h,bottom);j++){
        float dy=max(0.f,r-min(j-y,bottom-1-j)-.5f);
        float span=sqrtf(max(0.f,r*r-dy*dy));
        float core=border?sqrtf(max(0.f,(r-border)*(r-border)-dy*dy)):span;
        int cut=border&&dy>r-border;
        float start=r-span,end=cut?(float)(right-x):r-core;
        DWORD *row=p->bits+(size_t)j*p->pixels_w;
        for(int i=max(0,x+(int)start);i<min(p->pixels_w,right-(int)start);i++){
            float d=min(i-x,right-1-i)+1.f;
            if(d>=end+1){row[i]=inner;continue;}
            DWORD c=blend(outline,inner,(unsigned)(max(0.f,min(1.f,d-end))*256));
            row[i]=blend(row[i],c,(unsigned)(max(0.f,min(1.f,d-start))*256));
        }
    }
}
void rd_box(rd_paint *p,int x,int y,int width,int height,int r,COLORREF bg,COLORREF edge) {
    if (width<1 || height<1) return;
    if(r>0&&p->bits) {
        int x0=PX(x),y0=PX(y),x1=PX(x+width),y1=PX(y+height);
        curve(p,x0,y0,x1,y1,min(PX(r),min(x1-x0,y1-y0)/2),bg,edge);
        return;
    }
    HDC dc=p->dc;
    HGDIOBJ pen=SelectObject(dc,GetStockObject(DC_PEN)),brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCPenColor(dc,edge);
    SetDCBrushColor(dc,bg);
    if (!r) Rectangle(dc,PX(x),PX(y),PX(x+width),PX(y+height));
    else RoundRect(dc,PX(x),PX(y),PX(x+width),PX(y+height),PX(2*r),PX(2*r));
    SelectObject(dc,brush);
    SelectObject(dc,pen);
}
/* Sample the outlines in physical pixels. A single grayscale coverage value
   keeps colored fringes off small glyphs, including on rotated displays. */
static int draw_mask(rd_paint *p,RECT rc,const wchar_t *s,HFONT font,COLORREF color,UINT align) {
    LOGFONTW spec;
    if(!p->bits||!GetObjectW(font,sizeof(spec),&spec))return 0;
    int x=rc.left,y=rc.top,w=rc.right-x,h=rc.bottom-y;
    if(w<1||h<1||x>=p->pixels_w||y>=p->pixels_h||rc.right<=0||rc.bottom<=0)return 1;
    spec.lfHeight*=4;
    spec.lfQuality=ANTIALIASED_QUALITY;
    HFONT large=CreateFontIndirectW(&spec);
    HDC mask=CreateCompatibleDC(p->dc);
    HFONT old=mask&&large?SelectObject(mask,large):NULL;
    SIZE extent;
    if(old&&(align&DT_SINGLELINE)&&GetTextExtentPoint32W(mask,s,(int)wcslen(s),&extent)) {
        int needed=(extent.cx+3)/4+6;
        if(needed<w) {
            if(align&DT_CENTER)x+=(w-needed)/2;
            if(align&DT_RIGHT)x+=w-needed;
            w=needed;
        }
    }
    int ok=0;
    if(old&&(size_t)w*h<=256*1024) {
        int stride=w*4;
        BITMAPINFO bi={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=stride,.biHeight=-4*h,
            .biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
        DWORD *bits=NULL;
        HBITMAP image=CreateDIBSection(p->screen,&bi,DIB_RGB_COLORS,(void**)&bits,NULL,0);
        if(image){
            HBITMAP previous=SelectObject(mask,image);
            RECT bounds={0,0,stride,4*h};
            FillRect(mask,&bounds,GetStockObject(BLACK_BRUSH));
            SetTextColor(mask,RGB(255,255,255));SetBkMode(mask,TRANSPARENT);
            ok=DrawTextW(mask,s,-1,&bounds,align|DT_NOPREFIX);
            GdiFlush();
            DWORD ink=dib_color(color);
            for(int j=max(0,-y);j<min(h,p->pixels_h-y);j++){
                DWORD *row=p->bits+(size_t)(y+j)*p->pixels_w;
                for(int i=max(0,-x);i<min(w,p->pixels_w-x);i++){
                    unsigned sum=0;
                    for(int a=0;a<4;a++)for(int b=0;b<4;b++)
                        sum+=bits[(4*j+a)*stride+4*i+b]&255;
                    if(sum)row[x+i]=blend(row[x+i],ink,(sum*16+127)/255);
                }
            }
            SelectObject(mask,previous);
            DeleteObject(image);
        }
    }
    if(old)SelectObject(mask,old);
    if(mask)DeleteDC(mask);
    if(large)DeleteObject(large);
    return ok;
}
static void draw(rd_paint *p,int x,int y,int width,int height,const wchar_t *s,HFONT font,COLORREF color,UINT align) {
    RECT rc={PX(x),PX(y),PX(x+width),PX(y+height)};
    if (!(align&DT_WORDBREAK)) align|=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
    if(s&&*s&&!draw_mask(p,rc,s,font,color,align)){
        HFONT old=SelectObject(p->dc,font);
        SetTextColor(p->dc,color);
        DrawTextW(p->dc,s,-1,&rc,align|DT_NOPREFIX);
        SelectObject(p->dc,old);
    }
    DeleteObject(font);
}
void rd_label(rd_paint *p,int x,int y,int width,int height,const wchar_t *s,int size,int weight,COLORREF color,UINT align) {
    draw(p,x,y,width,height,s,fixed_font(p->dpi,size,weight,0),color,align);
}
void rd_glyph(rd_paint *p,int x,int y,int size,wchar_t ch,COLORREF color) {
    wchar_t s[2]={ch,0};
    draw(p,x-3,y-3,size+6,size+6,s,fixed_font(p->dpi,size,400,1),color,DT_CENTER);
}
void rd_logo(rd_paint *p,int x,int y,int units) {
    int size=rd_px(p->window,units);
    HICON icon=LoadImageW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(101),IMAGE_ICON,size,size,LR_SHARED);
    DrawIconEx(p->dc,rd_px(p->window,x),rd_px(p->window,y),icon,size,size,0,NULL,DI_NORMAL);
}
void rd_brand_window(HWND w) {
    HINSTANCE instance=GetModuleHandleW(NULL);
    HICON small=LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,rd_px(w,16),rd_px(w,16),LR_SHARED);
    HICON large=LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,rd_px(w,48),rd_px(w,48),LR_SHARED);
    SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)small);
    SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)large);
    rd_update_palette(w);
}
typedef struct { HFONT font; int size,weight; } field_font;
static LRESULT CALLBACK field_handler(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR data) {
    field_font *f=(field_font *)data;
    if (m==WM_NCDESTROY) {
        RemoveWindowSubclass(w,field_handler,id);
        DeleteObject(f->font);
        free(f);
    } else if (m==WM_DPICHANGED_AFTERPARENT) {
        rd_textfont(w,f->size,f->weight);
    } else if (m==WM_SETFOCUS || m==WM_KILLFOCUS) {
        InvalidateRect(GetParent(w),NULL,FALSE);
    }
    return DefSubclassProc(w,m,a,b);
}
void rd_textfont(HWND w,int size,int weight) {
    DWORD_PTR ptr=0;
    GetWindowSubclass(w,field_handler,1,&ptr);
    field_font *f=(field_font*)ptr;
    if (!f) {
        f=calloc(1,sizeof(*f));
        if (!f || !SetWindowSubclass(w,field_handler,1,(DWORD_PTR)f)) { free(f); return; }
    }
    HFONT old=f->font;
    *f=(field_font){rd_font(w,size,weight,0),size,weight};
    SendMessageW(w,WM_SETFONT,(WPARAM)f->font,TRUE);
    if (old) DeleteObject(old);
}
void rd_edit(HWND w,const wchar_t *hint,int limit) {
    SetWindowLongPtrW(w,GWL_EXSTYLE,GetWindowLongPtrW(w,GWL_EXSTYLE)&~WS_EX_CLIENTEDGE);
    SetWindowLongPtrW(w,GWL_STYLE,GetWindowLongPtrW(w,GWL_STYLE)&~WS_BORDER);
    SetWindowPos(w,NULL,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
    rd_textfont(w,16,400);
    SendMessageW(w,EM_SETLIMITTEXT,limit,0);
    if (hint) SendMessageW(w,EM_SETCUEBANNER,TRUE,(LPARAM)hint);
}
void rd_field(rd_paint *p,int id,int x,int y,int width,int height) {
    rd_box(p,x,y,width,height,7,PAPER,GetFocus()==GetDlgItem(p->window,id)?BRAND:rd_dark?LINE:RGB(198,211,228));
}
INT_PTR rd_colors(UINT msg,WPARAM wp,LPARAM lp,COLORREF bg) {
    HDC dc=(HDC)wp;
    if(msg==WM_CTLCOLORDLG) { SetDCBrushColor(dc,bg);return (INT_PTR)GetStockObject(DC_BRUSH); }
    if (msg==WM_CTLCOLORSTATIC || msg==WM_CTLCOLOREDIT || msg==WM_CTLCOLORLISTBOX || msg==WM_CTLCOLORBTN) {
        wchar_t cls[20];
        GetClassNameW((HWND)lp,cls,20);
        if (!_wcsicmp(cls,L"Edit") || msg==WM_CTLCOLORLISTBOX || msg==WM_CTLCOLOREDIT) bg=PAPER;
        SetBkColor(dc,bg);
        SetTextColor(dc,INK);
        SetDCBrushColor(dc,bg);
        return (INT_PTR)GetStockObject(DC_BRUSH);
    }
    return 0;
}
typedef struct {
    enum rd_variant style;
    wchar_t icon;
    int side;
    int hover,check,online;
    unsigned fade;
    void *preview;
    uint64_t stamp,last;
    char peer[10];
} face;
static void paint_button(HWND w,face *f) {
    rd_paint p;
    rd_begin(&p,w);
    wchar_t text[160]={0};
    GetWindowTextW(w,text,160);
    int flags=(int)SendMessageW(w,BM_GETSTATE,0,0);
    int pressed=flags&BST_PUSHED,enabled=IsWindowEnabled(w);
    int hot=f->hover && enabled;
    int focus=GetFocus()==w && !(SendMessageW(w,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    int selected=f->style==RD_SELECTED;
    int tab=selected||f->style==RD_TAB;
    COLORREF base=f->side?SIDE:PAPER,fg=INK,bg=base,border=bg;
    rd_box(&p,0,0,p.w+2,p.h+2,0,bg,bg);
    if(f->style==RD_CAPTION) {
        int state=(int)(INT_PTR)GetPropW(w,L"RD.CaptionState");
        int close=f->icon==0xe8bb;
        if(state||hot||pressed){
            int down=state==2||pressed;
            bg=close?(down?RGB(187,21,35):RGB(218,32,49)):(down?SOFT:SIDE);
            rd_box(&p,0,0,p.w+2,p.h+2,0,bg,bg);
            if(close)fg=RGB(255,255,255);
        }
        rd_glyph(&p,(p.w-12)/2,(p.h-12)/2,12,f->icon,fg);
    }else if(f->style==RD_NAV||f->style==RD_NAV_ACTIVE) {
        int current=f->style==RD_NAV_ACTIVE;
        COLORREF tint=current||hot?BRAND:INK;
        if(current||hot)rd_box(&p,0,1,p.w,p.h-2,7,current?SOFT:SIDE,current?SOFT:SIDE);
        if(current)rd_box(&p,0,8,3,p.h-16,1,BRAND,BRAND);
        rd_glyph(&p,14,(p.h-16)/2,16,f->icon,current||hot?BRAND:MUTED);
        rd_label(&p,42,0,p.w-46,p.h,text,15,current?600:400,tint,0);
    }else if(f->style==RD_DEVICE) {
        int j=(GetDlgCtrlID(w)-3100)%3;
        COLORREF fill=j==0?RGB(16,91,174):j==1?RGB(18,112,119):RGB(89,79,167);
        COLORREF glow=j==0?RGB(49,135,222):j==1?RGB(32,152,145):RGB(122,111,203);
        rd_box(&p,0,0,p.w,p.h,7,blend(fill,glow,f->fade),hot?BRAND:fill);
        rd_box(&p,p.w-114,8,102,70,25,glow,glow);
        rd_glyph(&p,p.w-86,20,45,0xe7f4,RGB(212,235,255));
        if(f->preview)rd_preview_paint(&p,f->preview);
        if(f->preview)rd_box(&p,9,9,27,27,7,RGB(18,42,73),RGB(18,42,73));
        rd_glyph(&p,14,14,16,f->icon,f->icon==0xe735?RGB(255,213,101):RGB(255,255,255));
        if(f->online||f->last){
            wchar_t stamp[40]=L"Подключено";
            if(!f->online){
                time_t last=(time_t)f->last;
                struct tm date={0};
                if(localtime_s(&date,&last)||!wcsftime(stamp,40,L"%d.%m  %H:%M",&date))stamp[0]=0;
            }
            if(*stamp){
                rd_box(&p,p.w-119,11,108,23,9,RGB(18,42,73),RGB(18,42,73));
                rd_box(&p,p.w-111,19,7,7,4,f->online?RGB(59,221,157):RGB(180,202,225),RGB(18,42,73));
                rd_label(&p,p.w-99,11,89,23,stamp,12,500,RGB(244,249,255),0);
            }
        }
        rd_label(&p,14,p.h-37,p.w-26,28,text,15,600,RGB(255,255,255),0);
    } else if (f->check==2) {
        /* Retain native auto-radio grouping, keyboard navigation and accessibility. */
        int on=SendMessageW(w,BM_GETCHECK,0,0)==BST_CHECKED, y=(p.h-18)/2;
        COLORREF ring=enabled&&(on||hot)?BRAND:MUTED;
        bg=on&&enabled?SOFT:enabled?blend(base,SOFT,f->fade):base;
        rd_box(&p,0,0,p.w,p.h,7,bg,bg);
        rd_box(&p,12,y,18,18,9,ring,ring);
        rd_box(&p,14,y+2,14,14,7,bg,bg);
        if(on)rd_box(&p,17,y+5,8,8,4,ring,ring);
        rd_label(&p,41,0,p.w-51,p.h,text,15,on?600:400,enabled?(on?BRAND:INK):MUTED,0);
    } else if (f->check) {
        int on=flags&BST_CHECKED, y=(p.h-17)/2;
        COLORREF fill=on ? BRAND:PAPER;
        if(!enabled) fill=on?RGB(177,197,225):SIDE;
        rd_box(&p,1,y,17,17,4,fill,on||hot?fill==PAPER?BRAND:fill:RGB(159,178,203));
        if(on) rd_glyph(&p,4,y+3,11,0xe73e,PAPER);
        rd_label(&p,26,0,p.w-26,p.h,text,14,400,enabled?(hot?BRAND:INK):MUTED,0);
    } else {
        switch (f->style) {
        case RD_PRIMARY:
            bg=border=pressed?RGB(14,68,164):hot?RGB(17,83,197):BLUE; fg=RGB(255,255,255);break;
        case RD_DANGER:
            bg=border=rd_dark?(hot?RGB(105,50,64):RGB(73,41,57)):hot?RGB(255,215,220):RGB(255,235,237); fg=DANGER;break;
        case RD_SECONDARY:
            bg=hot?SOFT:PAPER; border=hot?BRAND:rd_dark?LINE:RGB(194,209,230);fg=BRAND;break;
        case RD_TINT: bg=border=hot?(rd_dark?RGB(50,82,129):RGB(205,226,255)):SOFT;fg=BRAND;break;
        case RD_TAB: case RD_SELECTED:
            fg=selected||hot?BRAND:MUTED;break;
        default: bg=border=hot?SOFT:base;fg=hot?BRAND:f->style==RD_QUIET?MUTED:INK;break;
        }
        if (!enabled) {fg=RGB(147,161,182);bg=border=f->style==RD_PRIMARY?LINE:base;}
        if(tab&&p.w<60&&f->icon)text[0]=0;
        if(f->style==RD_ICON){text[0]=0;fg=hot?BRAND:enabled?MUTED:fg;}
        if(enabled&&!pressed&&(f->style==RD_PLAIN||f->style==RD_QUIET||f->style==RD_ICON))bg=border=blend(base,SOFT,f->fade);
        if(!tab)rd_box(&p,0,0,p.w,p.h,7,bg,border);
        if(selected) rd_box(&p,1,p.h-3,p.w-2,3,1,BRAND,BRAND);
        int sz=f->style==RD_PRIMARY?15:14,wt=tab||f->style==RD_PRIMARY?600:500;
        HFONT font=rd_font(w,sz,wt,0);
        HFONT old=SelectObject(p.dc,font);
        SIZE dim={0};
        GetTextExtentPoint32W(p.dc,text,(int)wcslen(text),&dim);
        SelectObject(p.dc,old);
        int group=f->icon && text[0]?23:0;
        int id=GetDlgCtrlID(w);
        int x=((id>=3100&&id<3109)||(id>=2050&&id<=2058))?12:max(2,(p.w-rd_units(w,dim.cx)-group)/2);
        if (f->icon) rd_glyph(&p,text[0]?x:(p.w-16)/2,(p.h-16)/2,16,f->icon,fg);
        if (text[0]) draw(&p,x+group,pressed?1:0,p.w-x-group-2,p.h,text,font,fg,0);
        else DeleteObject(font);
    }
    if (focus) {RECT rect={3,3,rd_px(w,p.w)-3,rd_px(w,p.h)-3}; DrawFocusRect(p.dc,&rect);}
    rd_end(&p);
}
static LRESULT CALLBACK face_handler(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR ptr) {
    face *f=(face *)ptr;
    switch(m) {
    case WM_PAINT:paint_button(w,f);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_MOUSEMOVE:
        if(!f->hover) {
            TRACKMOUSEEVENT t={sizeof(t),TME_LEAVE,w,0};
            TrackMouseEvent(&t);
            f->hover=1;SetTimer(w,421,15,NULL);InvalidateRect(w,NULL,FALSE);
        }
        break;
    case WM_MOUSELEAVE:f->hover=0;SetTimer(w,421,15,NULL);InvalidateRect(w,NULL,FALSE);break;
    case WM_TIMER:
        if(a==421){
            f->fade=f->hover?min(256u,f->fade+36):(f->fade>36?f->fade-36:0);
            if(f->fade==0||f->fade==256)KillTimer(w,421);
            InvalidateRect(w,NULL,FALSE);return 0;
        }
        break;
    case WM_SETCURSOR:SetCursor(LoadCursorW(NULL,f->style==RD_CAPTION?MAKEINTRESOURCEW(32512):MAKEINTRESOURCEW(32649)));return TRUE;
    case WM_NCDESTROY:
        KillTimer(w,421);rd_preview_free(f->preview);
        RemoveWindowSubclass(w,face_handler,id);
        free(f);break;
    case WM_ENABLE:case BM_SETSTATE:case BM_SETCHECK:case WM_SETTEXT:
    case WM_SETFOCUS:case WM_KILLFOCUS:case WM_UPDATEUISTATE:case BM_SETSTYLE:
        InvalidateRect(w,NULL,FALSE);break;
    }
    return DefSubclassProc(w,m,a,b);
}
void rd_style(HWND w,enum rd_variant style,wchar_t icon,COLORREF base) {
    DWORD_PTR ptr=0;
    GetWindowSubclass(w,face_handler,1,&ptr);
    face *f=(face*)ptr;
    if(!f) {
        f=calloc(1,sizeof(*f));
        if (!f || !SetWindowSubclass(w,face_handler,1,(DWORD_PTR)f)) {free(f);return;}
        LONG_PTR kind=GetWindowLongPtrW(w,GWL_STYLE)&BS_TYPEMASK;
        f->check=kind==BS_AUTORADIOBUTTON?2:kind==BS_AUTOCHECKBOX;
    }
    f->style=style;f->icon=icon;f->side=base==SIDE;
    InvalidateRect(w,NULL,FALSE);
}
HWND rd_button(HWND w,int id,const wchar_t *title,enum rd_variant style,wchar_t icon) {
    HWND h=CreateWindowExW(0,L"BUTTON",title,WS_CHILD|WS_TABSTOP|WS_VISIBLE|BS_PUSHBUTTON,
        0,0,0,0,w,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
    rd_style(h,style,icon,PAPER);
    return h;
}

void rd_device_tile(HWND window,const char *id,int active,uint64_t last,int preview){
    DWORD_PTR ptr=0;
    if(!GetWindowSubclass(window,face_handler,1,&ptr)||!ptr||strlen(id)!=9)return;
    face *f=(face *)ptr;
    uint64_t stamp=preview?rd_preview_stamp(id):0;
    if(f->stamp!=stamp||strcmp(f->peer,id)){
        rd_preview_free(f->preview);
        f->preview=stamp?rd_preview_load(id):NULL;
        f->stamp=stamp;
        strcpy(f->peer,id);
    }
    f->online=active;f->last=last;
    InvalidateRect(window,NULL,FALSE);
}
