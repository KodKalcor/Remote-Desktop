#ifndef RD_IDENTITY_H
#define RD_IDENTITY_H
#include "rd_session.h"

#define RD_ID_LEN 9
int rd_profile_path(wchar_t path[MAX_PATH],const wchar_t *file);
#define RD_PASSWORD_LEN 16
#define RD_DISCOVERY_PORT 21119
#define RD_ID_TTL 300000

typedef struct rd_network {
    char relay[256];
    uint16_t port;
    char second[256];
    uint16_t second_port;
} rd_network;

int rd_id_load(char id[10]);
int rd_id_parse(const char *text,char id[10]);
void rd_id_label(wchar_t label[16],const char *id);
void rd_id_room(const char *id,char room[9]);
int rd_password_new(char password[20]);
int rd_password_valid(const char *text);
int rd_password_key(const char *id,const char *password,unsigned char key[16]);
int rd_network_parse(const char *value,rd_network *network);
void rd_network_format(const rd_network *network,wchar_t value[544]);
int rd_network_route(const rd_network *net,const char *id,int host,int loopback,rd_transport_config *cfg);
/* An unconfigured Internet build must never open a LAN listener. */
#define RD_NETWORK_MISSING 1
int rd_network_default(rd_network *network);
int rd_network_personal(rd_network *network);
int rd_network_load(rd_network *network);
/* NULL restores the package default. An empty relay explicitly selects LAN. */
int rd_network_save(const rd_network *network);
SOCKET rd_discovery_open(int loopback);
void rd_discovery_tick(SOCKET socket,const char *id,uint16_t port);
int rd_discovery_resolve(const char *id,int loopback,char address[16],uint16_t *port);
#endif
