#ifndef RD_BOOK_H
#define RD_BOOK_H
#include "rd_ui.h"
#include "rd_catalog.h"
int rd_book_read(rd_catalog *snapshot);
int rd_book_commit(rd_ui *ui,const rd_catalog *merged,int clear,const rd_visit *visit);
void rd_account_show(HWND owner,rd_ui *ui);
int rd_account_tick(rd_ui *ui,int idle);
void rd_account_close(void);
#endif
