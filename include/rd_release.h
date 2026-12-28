#ifndef RD_RELEASE_H
#define RD_RELEASE_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define RD_CHANNEL "https://raw.githubusercontent.com/KodKalcor/Remote-Desktop/main/updates/v1.txt"
#define RD_DOWNLOAD "https://github.com/KodKalcor/Remote-Desktop/releases/download"
#define RD_RELEASE_PAGE "https://github.com/KodKalcor/Remote-Desktop/releases"
#define RD_MANIFEST_MAX 4096
#define RD_PACKAGE_LIMIT (256U*1024U*1024U)
enum rd_update_mode { RD_UPDATE_ASK, RD_UPDATE_AUTO, RD_UPDATE_NEVER };
typedef struct {
    char version[20];
    char url[256];
    uint32_t size;
    unsigned char sha256[32];
} rd_release;
/* 1 = newer signed package, 0 = current/ahead, -1 = malformed or untrusted. */
int rd_check_release(const char *current,const char *target,const void *data,size_t bytes,rd_release *out);
int rd_package_matches(const rd_release *release,FILE *stream);
int rd_version_number(const char *s,uint64_t *number);
int rd_update_due(int mode,int manual,int idle,uint64_t now,uint64_t next);
#endif
