#pragma once
#include "rd_catalog.h"
enum { VAULT_READ,VAULT_SAVE,VAULT_DELETE };
int dav_vault(int operation,rd_dav *account);
int dav_exchange(void *,const rd_dav *,const char *,const char *,size_t,char *,size_t *,char [192]);
