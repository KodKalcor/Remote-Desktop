#pragma once
#include "rd_protocol.h"
#include "rd_pacing.h"
#ifdef RD_BROADCAST
#include "ios_worker.h"
#else
#include <SDL.h>
#endif
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#if (defined(__ANDROID__) || defined(__IPHONEOS__) || defined(RD_PHONE_TEST)) && !defined(RD_BROADCAST)
#define RD_PHONE 1
#endif

enum { OFF, DIAL, WAIT, APPROVE, VERIFY, ACTIVE, ENDED };
typedef struct Link Link;
typedef struct App {
    Link *link;
    SDL_Window *window;
    SDL_Renderer *render;
    SDL_Texture *image;
    SDL_Rect frame;
    int hosting, state, access, focus, w, h, mouse_down;
    int quality, fps,fast;
    rd_pacing pace;
    rd_displays displays;
    int menu;
    Uint32 switch_seq;
    char target[10], pass[193], otp[7], id[10], status[192], comparison[10];
    int personal,method,registered,phone_protocol;
    int can_switch,switch_pending,redial,password_login;
    Uint32 issued, started, last, last_frame, seq, ack, ping;
} App;
int rd_open(App *app);
int rd_poll(App *app);
void rd_end(App *app);
int rd_send(App *app,int type,const void *data,unsigned len);
int rd_receive(App *app,int type,const unsigned char *data,unsigned len);
int rd_identity(App *app);
int rd_code(App *app);
int system_ready(int control);
#if !defined(__ANDROID__) && !defined(__IPHONEOS__) && !defined(RD_BROADCAST)
int system_displays(rd_displays *s);
int system_select(unsigned index);
int system_has_control(void);
#endif
int rd_supports_displays(App *a);
int system_capture(unsigned char **rgb,int *w,int *h);
void system_input(const uint32_t v[5]);
void system_release(void);
void system_stop(void);
void system_init(void);
#ifdef __ANDROID__
void system_bars(int dark);
SDL_Rect android_safe_area(int width,int height);
#endif
#if defined(__IPHONEOS__) || defined(RD_BROADCAST)
int rd_ios_load_key(const char *id,unsigned char key[16]);
#endif
#if defined(__IPHONEOS__) && !defined(RD_BROADCAST)
int rd_ios_save_key(const char *id,unsigned char *key);
void rd_ios_prepare_key(const char *id);
SDL_Rect ios_safe_area(SDL_Window *window,int width,int height,int dark);
int broadcast_start(App *app);
int broadcast_tick(App *app);
void broadcast_stop(void);
int broadcast_allow(void);
#endif
#if defined(__ANDROID__)
int touch_available(void);
void touch_settings(void);
void share_id(const char *id);
#endif
