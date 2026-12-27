/* Exercise the desktop painter at fractional DPI without changing the
 * monitor settings or displaying a top-level window. */
#include "rd_design.h"
#include <stdio.h>
#define CHECK(v) do { if(!(v)){fprintf(stderr,"%d dpi: %s (%d)\n",dpi,#v,__LINE__);return 1;} } while(0)
static int test(int dpi) {
    for(int x=0;x<500;x++){
        RECT a=rd_scaled_rect(dpi,x,2,33,27),b=rd_scaled_rect(dpi,x+33,2,51,27);
        CHECK(a.right==b.left&&b.right==MulDiv(x+84,dpi,96));
    }
    RECT bounds=rd_scaled_rect(dpi,0,0,252,60);
    HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,bounds.right,bounds.bottom,
        NULL,NULL,GetModuleHandleW(NULL),NULL);
    CHECK(window);
    rd_paint p={0};
    rd_begin(&p,window);
    CHECK(p.bits&&p.pixels_w==bounds.right&&p.pixels_h==bounds.bottom);
    p.dpi=dpi;p.w=252;p.h=60;
    rd_box(&p,0,0,p.w,p.h,0,0xffffff,0xffffff);
    rd_box(&p,6,6,48,48,24,BLUE,BLUE);
    rd_glyph(&p,74,20,20,0xe7f4,0);
    rd_label(&p,106,0,139,60,L"Монитор 1",16,600,0,0);
    GdiFlush();
    int curves=0,text=0,icons=0;
    for(int y=0;y<p.pixels_h;y++)for(int x=0;x<p.pixels_w;x++){
        DWORD c=p.bits[y*p.pixels_w+x]&0xffffff;
        if(x<MulDiv(60,dpi,96)){
            CHECK((c&255)>=220);
            if((c&255)>226&&(c&255)<255)curves++;
            if(x>MulDiv(20,dpi,96)&&x<MulDiv(40,dpi,96)&&y>MulDiv(20,dpi,96)&&y<MulDiv(40,dpi,96))
                CHECK(c==0x1864e2);
        }else{
            CHECK(GetRValue(c)==GetBValue(c)&&GetRValue(c)==GetGValue(c));
            if(c&&c!=0xffffff){
                if(x<MulDiv(100,dpi,96))icons++;
                else text++;
            }
        }
    }
    CHECK(curves>12&&icons>10&&text>50);
    printf("%d%%  blended pixels: disc %d, icon %d, text %d\n",MulDiv(dpi,100,96),curves,icons,text);
    rd_end(&p);
    DestroyWindow(window);
    return 0;
}
int main(void) {
    return test(96)||test(120)||test(144)||test(192);
}
