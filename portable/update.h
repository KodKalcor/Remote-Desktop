/* The SDL UI owns the state machine. Only one background fetch is active. */
#ifndef RD_APP_UPDATE
#define RD_APP_UPDATE
#include "rd_release.h"
#ifndef RD_VERSION
#define RD_VERSION "development"
#endif
void update_begin(void);
void update_poll(int idle);
int update_mode(void);
void update_set(int mode);
void update_now(void);
const char *update_status(void);
const char *update_notice(void);
void update_decide(int accept);
int update_pending(void);
int update_restart(void);
#endif
