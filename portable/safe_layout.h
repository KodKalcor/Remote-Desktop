/* Keep the safe rectangle in backing pixels. Mouse positions use window
 * points, touch positions are normalized to the whole display surface. */
typedef struct {
    int width,height,window_w,window_h;
    SDL_Rect content;
    int x,y,w,h; /* SDL viewport, in logical units */
    float scale;
} SafeLayout;
static SafeLayout safe_layout;

static SafeLayout make_safe_layout(int width,int height,SDL_Rect pixels,int viewer){
    SafeLayout l={.width=width,.height=height,.window_w=width,.window_h=height};
    SDL_Rect screen={0,0,width,height};
    if(!SDL_IntersectRect(&screen,&pixels,&l.content))return l;
    /* Leave a small gutter even if the status bar or gesture handle is hidden.
       Reserve it before fitting, so all home controls still fit short screens. */
    SDL_Rect *r=&l.content;
    const int gap=8;
    /* Round inward in logical units. Reserve one unit for a fractional
       origin so that a narrow notch never pushes the far edge offscreen. */
    double fit=SDL_min(r->w/(double)((viewer?420:400)+(r->x!=0)),
                       r->h/(double)((viewer?420:565)+gap*2+(r->y!=0)));
    float scale=nextafterf((float)fit,0.f);
    l.scale=scale;
    l.x=(int)ceil(r->x/(double)scale);
    l.y=(int)ceil(r->y/(double)scale)+gap;
    l.w=(int)floor((r->x+r->w)/(double)scale)-l.x;
    l.h=(int)floor((r->y+r->h)/(double)scale)-gap-l.y;
    /* Use these same pixel bounds to accept and translate input. */
    int right=(int)lround((l.x+l.w)*scale),bottom=(int)lround((l.y+l.h)*scale);
    r->x=(int)floor(l.x*scale);r->y=(int)floor(l.y*scale);
    r->w=right-r->x;r->h=bottom-r->y;
    return l;
}

/* Both SDL 2 and its compatibility layer expect the viewport in scaled
 * coordinates. Set the scale first, including on high-DPI Android screens. */
static void safe_viewport(SDL_Renderer *renderer,const SafeLayout *l,SDL_Rect area){
    if(!l->w||!l->h){SDL_RenderSetViewport(renderer,&area);return;}
    SDL_RenderSetScale(renderer,l->scale,l->scale);
    SDL_Rect view={l->x+area.x,l->y+area.y,area.w,area.h};
    SDL_RenderSetViewport(renderer,&view);
    /* A sliding page can temporarily extend beyond the safe rectangle. */
    if(area.x<0||area.x+area.w>l->w){
        int left=SDL_max(0,-area.x),right=SDL_min(area.w,l->w-area.x);
        SDL_RenderSetClipRect(renderer,&(SDL_Rect){left,0,right-left,area.h});
    }
}

static int content_event(const SafeLayout *l,SDL_Event *e){
    if(!l->width||!l->height)return 1;
    SDL_Rect r=l->content;
    int *x,*y;
    switch(e->type){
    case SDL_MOUSEMOTION:x=&e->motion.x;y=&e->motion.y;break;
    case SDL_MOUSEBUTTONDOWN:case SDL_MOUSEBUTTONUP:x=&e->button.x;y=&e->button.y;break;
#if SDL_VERSION_ATLEAST(2,26,0)
    case SDL_MOUSEWHEEL:x=&e->wheel.mouseX;y=&e->wheel.mouseY;break;
#endif
    case SDL_FINGERDOWN:case SDL_FINGERUP:case SDL_FINGERMOTION:
        if(!r.w||!r.h)return 0;
        e->tfinger.x=(e->tfinger.x*l->width-r.x)/r.w;
        e->tfinger.y=(e->tfinger.y*l->height-r.y)/r.h;
        e->tfinger.dx*=l->width/(float)r.w;e->tfinger.dy*=l->height/(float)r.h;
        return e->tfinger.x>=0&&e->tfinger.y>=0&&e->tfinger.x<1&&e->tfinger.y<1;
    default:return 1;
    }
    if(!r.w||!r.h||!l->window_w||!l->window_h)return 0;
    double px=*x*(double)l->width/l->window_w-r.x,py=*y*(double)l->height/l->window_h-r.y;
    if(px<0||py<0||px>=r.w||py>=r.h)return 0;
    *x=(int)(px*l->w/r.w);*y=(int)(py*l->h/r.h);
    return 1;
}
