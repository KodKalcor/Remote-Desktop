/* Rendering for phones and the portable desktop window. The only font read
 * by stb_truetype is the one linked into the executable at build time. */
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "rd_pair.h"
extern const unsigned char rd_typeface[],rd_icon[];
extern const int rd_icon_size;
enum { PAPER=0xffffff, BG=0xf5f7fb, INK=0x172b47, MUTED=0x536780, BLUE=0x1762df,
       TINT=0xe7efff, LINE=0xd9e1ef, RED=0xda424c, GREEN=0x008767 };
static SDL_Texture *atlas,*logo;
static stbtt_packedchar glyph[256];
static float baseline;
static int prepare_fonts(void) {
    stbtt_fontinfo font;
    if(!stbtt_InitFont(&font,rd_typeface,0))return 0;
    int asc,desc,gap;
    stbtt_GetFontVMetrics(&font,&asc,&desc,&gap);
    baseline=(asc+desc)*stbtt_ScaleForPixelHeight(&font,56)/2;
    unsigned char *alpha=calloc(1024,1024);
    stbtt_pack_context pack;
    if(!alpha||!stbtt_PackBegin(&pack,alpha,1024,1024,0,1,NULL))return 0;
    int ok=stbtt_PackFontRange(&pack,rd_typeface,0,56,32,96,glyph)&&
        stbtt_PackFontRange(&pack,rd_typeface,0,56,0x400,96,glyph+96);
    stbtt_PackEnd(&pack);
    if(!ok){free(alpha);return 0;}
    SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,1024,1024,32,SDL_PIXELFORMAT_RGBA32);
    if(!s){free(alpha);return 0;}
    for(int i=0;i<1024*1024;i++){
        unsigned char *p=(unsigned char*)s->pixels+4*i;
        p[0]=p[1]=p[2]=255;p[3]=alpha[i];
    }
    free(alpha);atlas=SDL_CreateTextureFromSurface(app.render,s);
    SDL_FreeSurface(s);
    int w,h,c;
    unsigned char *rgb=stbi_load_from_memory(rd_icon,rd_icon_size,&w,&h,&c,4);
    if(!rgb||!atlas)return 0;
    SDL_SetTextureScaleMode(atlas,SDL_ScaleModeLinear);
    s=SDL_CreateRGBSurfaceWithFormatFrom(rgb,w,h,32,w*4,SDL_PIXELFORMAT_RGBA32);
    if(s){SDL_SetWindowIcon(app.window,s);logo=SDL_CreateTextureFromSurface(app.render,s);SDL_FreeSurface(s);}
    stbi_image_free(rgb);
    return logo!=NULL;
}
static int symbol(const char **ptr) {
    const unsigned char *p=(const unsigned char*)*ptr;
    unsigned n=*p++;
    if(n>=192&&n<224&&(*p&192)==128)n=((n&31)<<6)|(*p++&63);
    else if(n>=128)while((*p&192)==128)p++;
    *ptr=(const char*)p;
    return n>=32&&n<=126?n-32:n>=1024&&n<1120?n-1024+96:'?'-32;
}
static void label(SDL_Rect r,const char *s,int fg,float size,int left) {
    if(!s||!*s||r.w<3)return;
    const char *q=s;float width=0;
    while(*q)width+=glyph[symbol(&q)].xadvance;
    if(width<=0)return;
    float k=SDL_min(size/56.f,(r.w-2)/width);
    float x=r.x+(left?0:(r.w-width*k)/2),y=r.y+r.h/2+baseline*k;
    SDL_SetTextureColorMod(atlas,fg>>16,fg>>8,fg);
    while(*s) {
        stbtt_packedchar g=glyph[symbol(&s)];
        SDL_Rect src={g.x0,g.y0,g.x1-g.x0,g.y1-g.y0};
        SDL_FRect dst={x+g.xoff*k,y+g.yoff*k,src.w*k,src.h*k};
        if(src.w)SDL_RenderCopyF(app.render,atlas,&src,&dst);
        x+=g.xadvance*k;
    }
}
static void text(SDL_Rect r,const char *s,int fg,float size){label(r,s,fg,13*size,0);}
static void rounded(SDL_Rect r,int radius,int bg) {
    color(bg);
    SDL_Rect body={r.x,r.y+radius,r.w,r.h-2*radius};
    SDL_RenderFillRect(app.render,&body);
    for(int i=0;i<radius;i++){
        int dx=radius-(int)(SDL_sqrt(radius*radius-(radius-i-.5)*(radius-i-.5))+.5);
        SDL_RenderDrawLine(app.render,r.x+dx,r.y+i,r.x+r.w-1-dx,r.y+i);
        SDL_RenderDrawLine(app.render,r.x+dx,r.y+r.h-1-i,r.x+r.w-1-dx,r.y+r.h-1-i);
    }
}
static int hit(SDL_Rect r) {
    if(click&&mx>=r.x&&mx<r.x+r.w&&my>=r.y&&my<r.y+r.h){click=0;return 1;}
    return 0;
}
static int button(int x,int y,int w,const char *s,int bg) {
    SDL_Rect r={x,y,w,42};
    rounded(r,9,bg);
    label((SDL_Rect){x+5,y,w-10,42},s,bg==TINT?BLUE:bg==PAPER?INK:PAPER,20,0);
    return hit(r);
}
static void star(int x,int y,int on) {
    SDL_Point points[11];
    for(int i=0;i<=10;i++) {
        float a=i*.62831853f;
        int r=(i&1)?6:12;
        points[i]=(SDL_Point){x+(int)roundf(sinf(a)*r),y-(int)roundf(cosf(a)*r)};
    }
    color(on?0xffab22:MUTED);
    SDL_RenderDrawLines(app.render,points,11);
    for(int i=0;i<=10;i++)points[i].x++;
    SDL_RenderDrawLines(app.render,points,11);
}
