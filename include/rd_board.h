#ifndef RD_BOARD_H
#define RD_BOARD_H
#include "rd_design.h"
enum { BOARD_LEFT=4401, BOARD_RIGHT, BOARD_FOLDER, BOARD_ACCEPT, BOARD_DECLINE, BOARD_BACK, BOARD_REFRESH, BOARD_SEND_FOLDER };
void rd_board_create(HWND window);
void rd_board_layout(HWND window,int active,int only,int w,int h);
void rd_board_paint(rd_paint *p,const wchar_t *peer);
void rd_board_reset(HWND owner);
int rd_board_message(rd_transfer *t,HWND owner,rd_connection *peer,rd_message_type type,const void *data,uint32_t n,rd_report report);
void rd_board_action(int id,rd_transfer *t,HWND owner,rd_connection *peer,rd_report report);
#endif
