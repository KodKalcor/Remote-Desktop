#ifndef RD_DEVICES_H
#define RD_DEVICES_H
#include "rd_transport.h"
#include <windows.h>
#define RD_PROOF_BYTES 129
#define RD_DEVICE_LIMIT 48
#define RD_DEVICE_RIGHTS 31
typedef struct rd_device {
    unsigned char key[64];
    wchar_t name[48];
    unsigned mask;
} rd_device;
typedef struct rd_trust {
    unsigned version,advertise,listed_only,count;
    rd_device devices[RD_DEVICE_LIMIT];
} rd_trust;
int rd_trust_read(rd_trust *settings);
int rd_trust_write(const rd_trust *settings);
int rd_trust_lookup(rd_device *peer);
int rd_device_proof(const unsigned char channel[32],unsigned char frame[RD_PROOF_BYTES]);
int rd_check_device(const unsigned char channel[32],const unsigned char *p,size_t n,rd_device *peer);
int rd_device_self(wchar_t text[48]);
int rd_device_send(rd_connection *c);
int rd_device_receive(rd_connection *c,const void *data,size_t n,rd_device *peer);
void rd_key_label(const unsigned char key[64],wchar_t text[48]);
int rd_devices_dialog(HWND parent,rd_device *current);
#endif
