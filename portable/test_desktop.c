/* No socket, system settings, user files or live screen are used. */
#define RD_TEST_DESKTOP 1
#include "test_ui.h"
static int mode=1,pending=0,checked=0;
int update_mode(void){return mode;}
void update_set(int n){mode=n;}
int update_pending(void){return pending;}
void update_decide(int accept){pending=0;}
void update_now(void){checked++;}
const char *update_status(void){return "Обновления с GitHub";}

static void press(int x,int y){
    mx=x;my=y;click=1;
    screen(850,620);
    click=0;
}
int main(void){
    if(SDL_Init(SDL_INIT_TIMER|SDL_INIT_VIDEO))return 1;
    SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,850,620,32,SDL_PIXELFORMAT_RGBA32);
    CHECK(s&&(app.render=SDL_CreateSoftwareRenderer(s))&&prepare_fonts());
    app.state=OFF;
    press(759,32);CHECK(pane==2);
    for(night=0;night<2;night++){
        for(int i=0;i<(int)SDL_arraysize(desktop_pages);i++){
            press(63,125+46*i+(i>=6?14:0));
            CHECK(desktop_index()==i);
            screen(850,620);
            SDL_Rect view;SDL_RenderGetViewport(app.render,&view);
            CHECK(!view.x&&!view.y&&view.w==850&&view.h==620);
            screen(720,620);
        }
    }
    night=0;
    press(64,124);CHECK(pane==2);
    press(495,170);CHECK(night);
    press(495,288);CHECK(book.layout);
    desktop_key(SDLK_DOWN);CHECK(pane==6);
    press(490,218);CHECK(app.focus==5);
    typed("example password");
    desktop_key(SDLK_DOWN);CHECK(pane==6);
    press(64,217);CHECK(pane==13&&app.focus==0&&!newpass[0]);
    press(540,181);CHECK(!book.history);
    press(500,269);CHECK(ask);
    desktop_key(SDLK_DOWN);CHECK(pane==14&&!ask);
    press(730,187);CHECK(book.quality==2);
    press(595,352);CHECK(!book.per_device);
    press(69,417);CHECK(pane==8);
    press(555,282);CHECK(mode==2);
    press(358,463);CHECK(checked==1);
    pending=1;press(70,462);CHECK(!pending&&pane==7);
    press(291,21);CHECK(!pane&&!app.focus);
    SDL_DestroyRenderer(app.render);SDL_FreeSurface(s);SDL_Quit();
    puts("Desktop settings, shortcuts, scoped fields and navigation passed");
    return 0;
}
