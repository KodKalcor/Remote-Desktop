/* SDL receives events across the whole window. Only draw inside the safe
 * rectangle and use the same origin when interpreting a finger or mouse. */
typedef struct {
    int width,height;
    SDL_Rect content;
} SafeLayout;
static SafeLayout safe_layout;

static SafeLayout make_safe_layout(int width,int height,SDL_Rect pixels,int viewer){
    if(pixels.w<=0||pixels.h<=0)pixels=(SDL_Rect){0,0,width,height};
    double scale=viewer?SDL_min(pixels.w,pixels.h)/420.0:SDL_min(pixels.w/400.0,pixels.h/565.0);
    SafeLayout layout={
        (int)lround(width/scale),(int)lround(height/scale),
        {(int)lround(pixels.x/scale),(int)lround(pixels.y/scale),
         (int)lround(pixels.w/scale),(int)lround(pixels.h/scale)}
    };
    return layout;
}

static int content_event(const SafeLayout *layout,SDL_Event *e){
    SDL_Rect r=layout->content;
    if(!r.w||!r.h)return 1;
    switch(e->type){
    case SDL_MOUSEMOTION:
        e->motion.x-=r.x;e->motion.y-=r.y;
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        e->button.x-=r.x;e->button.y-=r.y;
        if(e->type==SDL_MOUSEBUTTONDOWN)
            return e->button.x>=0&&e->button.y>=0&&e->button.x<r.w&&e->button.y<r.h;
        break;
    case SDL_FINGERDOWN:
    case SDL_FINGERUP:
    case SDL_FINGERMOTION:
        e->tfinger.x=(e->tfinger.x*layout->width-r.x)/r.w;
        e->tfinger.y=(e->tfinger.y*layout->height-r.y)/r.h;
        if(e->type==SDL_FINGERDOWN)
            return e->tfinger.x>=0&&e->tfinger.y>=0&&e->tfinger.x<1&&e->tfinger.y<1;
        break;
    }
    /* A drag that leaves the content still needs its release event. */
    return 1;
}
