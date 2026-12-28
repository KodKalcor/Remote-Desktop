#ifndef RD_UPDATES_H
#define RD_UPDATES_H
#include <windows.h>
#include "rd_release.h"
#define RD_UPDATE_TIMER 96
void rd_updates_init(HWND w);
void rd_updates_tick(HWND window,int idle);
void rd_updates_controls(HWND dialog);
void rd_updates_save(HWND dialog,int manual);
int rd_update_worker(void);
int rd_update_probe(const char *target);
#endif
