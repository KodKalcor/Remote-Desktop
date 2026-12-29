#ifndef RD_AUDIO_H
#define RD_AUDIO_H
#include "rd_transport.h"

typedef struct rd_sound rd_sound;
rd_sound *rd_sound_open(void);
int rd_sound_send(rd_sound *source,rd_connection *peer);
int rd_sound_play(rd_sound **sink,const void *payload,size_t size,int volume);
void rd_sound_close(rd_sound **sound);
#endif
