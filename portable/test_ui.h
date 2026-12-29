/* Run the outgoing session on an offscreen surface. No live desktop or sockets. */
#define RD_PHONE_TEST 1
#define SDL_MAIN_HANDLED
#include "portable.h"
#ifdef RD_TEST_DESKTOP
#undef RD_PHONE
#endif
static char *fake_profile(const char *org,const char *appname){(void)org;(void)appname;return NULL;}
#define SDL_GetPrefPath fake_profile
#define main unused_ui_entry
#include "app.c"
#undef main
#define CHECK(test) do{if(!(test)){fprintf(stderr,"UI test failed on line %d: %s\n",__LINE__,#test);return 1;}}while(0)
static int messages[256],last_action,last_x,last_y,last_button,last_key,selected;
static int fake_display;
int rd_open(App *a){return -1;}
int rd_poll(App *a){return 0;}
void rd_end(App *a){}
int rd_supports_displays(App *a){return 0;}
int rd_code(App *a){return 0;}
int rd_identity(App *a){return 0;}
int system_ready(int c){return fake_display;}
int system_displays(rd_displays *s){s->count=s->active=1;return fake_display;}
int system_select(unsigned i){return 0;}
int system_has_control(void){return fake_display;}
int system_capture(unsigned char **out,int *w,int *h){return 0;}
void system_input(const uint32_t v[5]){}
void system_release(void){}
void system_stop(void){}
void system_init(void){}
int phone_document(int op,const char *path,const char *name,char result[256]){return 0;}
int rd_send(App *a,int type,const void *p,unsigned n){
    if(type==RD_MSG_SWITCH_LOGIN&&(n||p))return -1;
    if(type==RD_MSG_INPUT&&n==20){
        uint32_t words[5];memcpy(words,p,20);
        last_action=ntohl(words[0]);last_x=ntohl(words[1]);last_y=ntohl(words[2]);last_button=ntohl(words[3]);
        if(last_action==4)last_key=last_x;
    }
    if(type==RD_MSG_SELECT_DISPLAY&&n==1)selected=*(const unsigned char*)p;
    messages[type]++;return 0;
}
