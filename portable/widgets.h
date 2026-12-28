/* Rendering for phones and the portable desktop window. The only font read
 * by stb_truetype is the one linked into the executable at build time. */
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "rd_pair.h"
extern const unsigned char rd_typeface[],rd_icon[];
extern const int rd_icon_size;
static int night;
#define PAPER (night?0x1d2a3a:0xffffff)
#define BG    (night?0x101924:0xf5f7fb)
#define INK   (night?0xf3f7ff:0x172b47)
#define MUTED (night?0xacbdd2:0x536780)
#define BLUE  (night?0x84b6ff:0x1762df)
#define TINT  (night?0x253e60:0xe7efff)
#define LINE  (night?0x52667e:0xd9e1ef)
#define GREEN (night?0x65d9ad:0x008767)
#define RED   (night?0xff818b:0xda424c)
#define ACCENT_TEXT (night?0x0b1b2e:0xffffff)
static SDL_Texture *atlas,*logo;
static stbtt_packedchar glyph[256];
static float baseline;
enum { FONT_PX=96, ATLAS_SIZE=2048 };
static int prepare_fonts(void) {
    stbtt_fontinfo font;
    if(!stbtt_InitFont(&font,rd_typeface,0))return 0;
    int asc,desc,gap;
    stbtt_GetFontVMetrics(&font,&asc,&desc,&gap);
    baseline=(asc+desc)*stbtt_ScaleForPixelHeight(&font,FONT_PX)/2;
    unsigned char *alpha=calloc(ATLAS_SIZE,ATLAS_SIZE);
    stbtt_pack_context pack;
    if(!alpha||!stbtt_PackBegin(&pack,alpha,ATLAS_SIZE,ATLAS_SIZE,0,1,NULL))return 0;
    int ok=stbtt_PackFontRange(&pack,rd_typeface,0,FONT_PX,32,96,glyph)&&
        stbtt_PackFontRange(&pack,rd_typeface,0,FONT_PX,0x400,96,glyph+96);
    stbtt_PackEnd(&pack);
    if(!ok){free(alpha);return 0;}
    SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,ATLAS_SIZE,ATLAS_SIZE,32,SDL_PIXELFORMAT_RGBA32);
    if(!s){free(alpha);return 0;}
    for(int i=0;i<ATLAS_SIZE*ATLAS_SIZE;i++){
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
    if(logo)SDL_SetTextureScaleMode(logo,SDL_ScaleModeLinear);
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
    float k=SDL_min(size/(float)FONT_PX,(r.w-2)/width);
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
    if(r.w<1||r.h<1)return;
    radius=SDL_min(radius,SDL_min(r.w,r.h)/2);
    if(radius<1){color(bg);SDL_RenderFillRect(app.render,&r);return;}
    /* Keep curves in logical coordinates until the GPU scales to display pixels. */
    enum { SEG=12, COUNT=4*(SEG+1) };
    SDL_Vertex v[1+2*COUNT];int indices[9*COUNT];
    SDL_Color fill={bg>>16,bg>>8,bg,255},edge=fill;edge.a=0;
    float scale=1.f;SDL_RenderGetScale(app.render,&scale,NULL);
    float aa=.6f/SDL_max(1.f,scale);
    v[0]=(SDL_Vertex){{r.x+r.w*.5f,r.y+r.h*.5f},fill,{0,0}};
    for(int i=0;i<COUNT;i++) {
        int corner=i/(SEG+1);
        float t=(corner+i%(SEG+1)/(float)SEG)*1.57079633f;
        int x=r.x+(corner==0||corner==3?r.w-radius:radius);
        int y=r.y+(corner<2?r.h-radius:radius);
        float a=cosf(t),b=sinf(t);
        int k=1+2*i,j=1+2*((i+1)%COUNT);
        v[k]=(SDL_Vertex){{x+(radius-aa)*a,y+(radius-aa)*b},fill,{0,0}};
        v[k+1]=(SDL_Vertex){{x+(radius+aa)*a,y+(radius+aa)*b},edge,{0,0}};
        int tri[]={0,k,j,k,j,k+1,k+1,j,j+1};
        memcpy(indices+i*9,tri,sizeof(tri));
    }
    SDL_SetRenderDrawBlendMode(app.render,SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(app.render,NULL,v,1+2*COUNT,indices,9*COUNT);
}
static int hit(SDL_Rect r) {
    if(click&&mx>=r.x&&mx<r.x+r.w&&my>=r.y&&my<r.y+r.h){click=0;return 1;}
    return 0;
}
static int button(int x,int y,int w,const char *s,int bg) {
    SDL_Rect r={x,y,w,42};
    rounded(r,9,bg);
    label((SDL_Rect){x+5,y,w-10,42},s,bg==TINT?BLUE:bg==PAPER?INK:(bg==BLUE||bg==RED)?ACCENT_TEXT:0xffffff,20,0);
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
