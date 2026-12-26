#pragma once
/* The ReplayKit extension has no SDL window and does not link UIKit's SDL main. */
#include <stdatomic.h>
#include <stdbool.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>
typedef uint32_t Uint32;
typedef void SDL_Window, SDL_Texture, SDL_Renderer;
typedef struct {int x,y,w,h;} SDL_Rect;
typedef atomic_int SDL_atomic_t;
#define SDL_AtomicSet atomic_store
#define SDL_AtomicGet atomic_load
static inline Uint32 SDL_GetTicks(void) {
    return (Uint32)(clock_gettime_nsec_np(CLOCK_MONOTONIC)/1000000);
}
typedef struct { pthread_t id; int (*fn)(void*); void *arg; } SDL_Thread;
static inline void *run_thread(void *ptr) {
    SDL_Thread *t=ptr;t->fn(t->arg);return NULL;
}
static inline SDL_Thread *SDL_CreateThread(int (*fn)(void*),const char *name,void *arg) {
    SDL_Thread *t=calloc(1,sizeof(*t));
    if(!t)return NULL;
    t->fn=fn;t->arg=arg;
    if(pthread_create(&t->id,NULL,run_thread,t)){free(t);return NULL;}
    return t;
}
static inline void SDL_WaitThread(SDL_Thread *t,int *status) {
    pthread_join(t->id,NULL);free(t);
}
