#ifndef RD_CATALOG_H
#define RD_CATALOG_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define RD_CONTACT_LIMIT 512
#define RD_HISTORY_LIMIT 256
#define RD_DAV_LIMIT (1024*1024)
#define RD_DAV_FILE "remote-desktop-v1.json"
/* Only these records may leave the device. Trust keys, passwords, local paths,
   permissions and screenshots have no representation in the sync format. */
typedef struct rd_person {
    char id[10],name[128],group[64];
    uint64_t changed,visit;
    int favorite,deleted;
} rd_person;
typedef struct rd_visit {
    char id[10];
    uint64_t when;
    unsigned seconds,access;
} rd_visit;
typedef struct rd_catalog {
    unsigned count,used;
    uint64_t cleared;
    rd_person contacts[RD_CONTACT_LIMIT];
    rd_visit history[RD_HISTORY_LIMIT];
} rd_catalog;
typedef struct rd_dav {
    char folder[1024],user[192],secret[256];
    int automatic;
} rd_dav;
enum rd_dav_result {
    RD_SYNC_OK=0,RD_SYNC_CONFIG,RD_SYNC_NETWORK,RD_SYNC_AUTH,RD_SYNC_RESOURCE,
    RD_SYNC_CHANGED,RD_SYNC_LIMIT,RD_SYNC_INVALID,RD_SYNC_UNSAFE,RD_SYNC_LOCAL
};
uint64_t rd_catalog_time(void);
rd_person *rd_catalog_find(rd_catalog *data,const char *id);
int rd_catalog_edit(rd_catalog *data,const char *id,const char *name,const char *group,int favorite,int remove);
int rd_catalog_visit(rd_catalog *data,const rd_visit *visit);
void rd_catalog_clear(rd_catalog *data);
int rd_catalog_parse(rd_catalog *out,const char *buf,size_t n);
char *rd_catalog_write(const rd_catalog *book,size_t *size);
int rd_catalog_merge(rd_catalog *local,const rd_catalog *remote);
int rd_dav_valid(const rd_dav *settings);
int rd_dav_basic(const rd_dav *settings,char out[640]);
int rd_dav_etag(const char *etag);
const char *rd_sync_status(int code);
/* GET when upload is NULL. PUT is conditional on a strong ETag or nonexistence.
   Return the HTTP status, zero on network failure. No redirects. */
typedef int (*rd_http_fn)(void *ctx,const rd_dav *account,const char *url,
     const char *upload,size_t length,char *response,size_t *received,char etag[192]);
int rd_sync_run(const rd_dav *account,rd_catalog *data,rd_http_fn request,void *ctx);
#endif
