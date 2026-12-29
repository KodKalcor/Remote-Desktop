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
#ifndef RD_PHONE
static SDL_Texture *desk_atlas;
static stbtt_packedchar desk_glyph[256];
enum { DESK_FONT_PX=24 };
#endif
static int punctuation[]={0xab,0xbb,0xb7,0xd7,0x2014,0x2026,0x2190,0x2192,
                          0x2013,0x2022,0x2116,0x201c,0x201d,0x2019,0xa0,0xb0};
static float baseline;
enum { FONT_PX=96, ATLAS_SIZE=2048 };
static SDL_Texture *font_texture(int size,int px,stbtt_packedchar *chars) {
    unsigned char *alpha=calloc(size,size);
    stbtt_pack_context pack;
    if(!alpha)return NULL;
    if(!stbtt_PackBegin(&pack,alpha,size,size,0,1,NULL)){free(alpha);return NULL;}
    int ok=stbtt_PackFontRange(&pack,rd_typeface,0,px,32,96,chars)&&
        stbtt_PackFontRange(&pack,rd_typeface,0,px,0x400,96,chars+96);
    stbtt_pack_range extra={.font_size=px,.array_of_unicode_codepoints=punctuation,
                            .num_chars=SDL_arraysize(punctuation),.chardata_for_range=chars+192};
    if(ok)ok=stbtt_PackFontRanges(&pack,rd_typeface,0,&extra,1);
    stbtt_PackEnd(&pack);
    if(!ok){free(alpha);return NULL;}
    SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,size,size,32,SDL_PIXELFORMAT_RGBA32);
    if(!s){free(alpha);return NULL;}
    for(int i=0;i<size*size;i++){
        unsigned char *p=(unsigned char*)s->pixels+4*i;
        p[0]=p[1]=p[2]=255;p[3]=alpha[i];
    }
    free(alpha);
    SDL_Texture *texture=SDL_CreateTextureFromSurface(app.render,s);
    SDL_FreeSurface(s);
    if(texture)SDL_SetTextureScaleMode(texture,SDL_ScaleModeLinear);
    return texture;
}
static int prepare_fonts(void) {
    stbtt_fontinfo font;
    if(!stbtt_InitFont(&font,rd_typeface,0))return 0;
    int asc,desc,gap;
    stbtt_GetFontVMetrics(&font,&asc,&desc,&gap);
    baseline=(asc+desc)*stbtt_ScaleForPixelHeight(&font,FONT_PX)/2;
    atlas=font_texture(ATLAS_SIZE,FONT_PX,glyph);
    if(!atlas)return 0;
#ifndef RD_PHONE
    /* Downsampling a 96px glyph with one bilinear sample loses thin strokes at 1x. */
    desk_atlas=font_texture(768,DESK_FONT_PX,desk_glyph);
#endif
    int w,h,c;
    unsigned char *rgb=stbi_load_from_memory(rd_icon,rd_icon_size,&w,&h,&c,4);
    if(!rgb)return 0;
    SDL_Surface *s=SDL_CreateRGBSurfaceWithFormatFrom(rgb,w,h,32,w*4,SDL_PIXELFORMAT_RGBA32);
    if(s){SDL_SetWindowIcon(app.window,s);logo=SDL_CreateTextureFromSurface(app.render,s);SDL_FreeSurface(s);}
    stbi_image_free(rgb);
    if(logo)SDL_SetTextureScaleMode(logo,SDL_ScaleModeLinear);
    return logo!=NULL;
}
static int symbol(const char **ptr) {
    const unsigned char *p=(const unsigned char*)*ptr;
    unsigned n=*p++;
    if(n>=194&&n<224&&(*p&192)==128)n=((n&31)<<6)|(*p++&63);
    else if(n>=224&&n<240&&(p[0]&192)==128&&(p[1]&192)==128){
        n=((n&15)<<12)|((p[0]&63)<<6)|(p[1]&63);p+=2;
        if(n<2048)n='?';
    }else if(n>=128){while((*p&192)==128)p++;n='?';}
    *ptr=(const char*)p;
    if(n>=32&&n<=126)return (int)n-32;
    if(n>=1024&&n<1120)return (int)n-1024+96;
    for(unsigned i=0;i<SDL_arraysize(punctuation);i++)if(n==(unsigned)punctuation[i])return 192+(int)i;
    return '?'-32;
}
static void label(SDL_Rect r,const char *s,int fg,float size,int left) {
    if(!s||!*s||r.w<3)return;
    const char *q=s;float width=0;
    while(*q)width+=glyph[symbol(&q)].xadvance;
    if(width<=0)return;
    float k=SDL_min(size/(float)FONT_PX,(r.w-2)/width);
    float x=r.x+(left?0:(r.w-width*k)/2),y=r.y+r.h/2+baseline*k;
    SDL_Texture *font=atlas;
    const stbtt_packedchar *chars=glyph;
#ifndef RD_PHONE
    float scale;
    SDL_RenderGetScale(app.render,&scale,NULL);
    if(desk_atlas&&k*FONT_PX*scale<=35){
        font=desk_atlas;chars=desk_glyph;k*=FONT_PX/(float)DESK_FONT_PX;
    }
#endif
    SDL_SetTextureColorMod(font,fg>>16,fg>>8,fg);
    while(*s) {
        stbtt_packedchar g=chars[symbol(&s)];
        SDL_Rect src={g.x0,g.y0,g.x1-g.x0,g.y1-g.y0};
        SDL_FRect dst={x+g.xoff*k,y+g.yoff*k,src.w*k,src.h*k};
        if(src.w)SDL_RenderCopyF(app.render,font,&src,&dst);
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
static void glyph_line(float x,float y,float a,float b) {
    float dx=a-x,dy=b-y,len=sqrtf(dx*dx+dy*dy);
    if(len<.01f)return;
    dx/=len;dy/=len;
    float scale;SDL_RenderGetScale(app.render,&scale,NULL);
    float aa=.6f/SDL_max(1.f,scale),half=.85f;
    SDL_Color ink;SDL_GetRenderDrawColor(app.render,&ink.r,&ink.g,&ink.b,&ink.a);
    SDL_Vertex v[8];int ix[18];
    for(int i=0;i<4;i++){
        float p=(i<2?-1:1)*(half+(i==0||i==3?aa:-aa));
        SDL_Color color=ink;if(i==0||i==3)color.a=0;
        v[2*i]=(SDL_Vertex){{x-dy*p-dx*.45f,y+dx*p-dy*.45f},color,{0,0}};
        v[2*i+1]=(SDL_Vertex){{a-dy*p+dx*.45f,b+dx*p+dy*.45f},color,{0,0}};
        if(i<3){int j=i*2,t[]={j,j+1,j+2,j+2,j+1,j+3};memcpy(ix+i*6,t,sizeof(t));}
    }
    SDL_SetRenderDrawBlendMode(app.render,SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(app.render,NULL,v,8,ix,18);
}
static void star(int x,int y,int on) {
    SDL_FPoint points[11];
    for(int i=0;i<=10;i++) {
        float a=i*.62831853f;
        int r=(i&1)?6:12;
        points[i]=(SDL_FPoint){x+sinf(a)*r,y-cosf(a)*r};
    }
    color(on?0xffab22:MUTED);
    for(int i=0;i<10;i++)glyph_line(points[i].x,points[i].y,points[i+1].x,points[i+1].y);
}
