#pragma once
#include "rd_identity.h"
int rd_otp_enabled(void);
int rd_otp_configure(HWND owner,const char *id);
int rd_otp_prompt(HWND owner,char code[7]);
int rd_otp_verify(const char code[6]);
int rd_otp_enroll(const unsigned char key[20],const char code[6]);
int rd_otp_value(const unsigned char key[20],uint64_t step,char code[7]);
