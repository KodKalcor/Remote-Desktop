#include "rd_otp.h"
#include <bcrypt.h>
#include <wincrypt.h>
#include <qrcodegen.h>
#include <stdio.h>
#include <time.h>
#include <string.h>

typedef struct { uint64_t step; unsigned char key[20]; } secret;
typedef struct {
    int existing,remote;
    unsigned char key[20],qr[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    char answer[7];
} settings;

int rd_otp_value(const unsigned char key[20],uint64_t step,char code[7]) {
    unsigned char msg[8],digest[20];
    for(int i=0;i<8;i++)msg[7-i]=(unsigned char)(step>>(8*i));
    BCRYPT_ALG_HANDLE alg=NULL;
    BCRYPT_HASH_HANDLE hash=NULL;
    int bad=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA1_ALGORITHM,NULL,BCRYPT_ALG_HANDLE_HMAC_FLAG)||
        BCryptCreateHash(alg,&hash,NULL,0,(PUCHAR)key,20,0)||BCryptHashData(hash,msg,8,0)||
        BCryptFinishHash(hash,digest,20,0);
    if(hash)BCryptDestroyHash(hash);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    if(bad)return -1;
    unsigned char *p=digest+(digest[19]&15);
    unsigned value=((unsigned)(p[0]&127)<<24)|(p[1]<<16)|(p[2]<<8)|p[3];
    snprintf(code,7,"%06u",value%1000000);
    SecureZeroMemory(digest,sizeof(digest));
    return 0;
}
static int read_key(secret *s) {
    wchar_t path[MAX_PATH];
    if(rd_profile_path(path,L"otp.key"))return -1;
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(f==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
    unsigned char buf[4096];
    DATA_BLOB enc={0,buf},plain={0};
    int ok=ReadFile(f,buf,sizeof(buf),&enc.cbData,NULL)&&enc.cbData&&enc.cbData<sizeof(buf);
    CloseHandle(f);
    if(!ok||!CryptUnprotectData(&enc,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&plain))return -1;
    ok=plain.cbData==sizeof(*s);
    if(ok)memcpy(s,plain.pbData,sizeof(*s));
    SecureZeroMemory(plain.pbData,plain.cbData);LocalFree(plain.pbData);
    return ok?1:-1;
}
static int store_key(secret *s,int replace) {
    wchar_t path[MAX_PATH],tmp[MAX_PATH];
    DATA_BLOB plain={sizeof(*s),(BYTE*)s},enc={0};
    if(rd_profile_path(path,L"otp.key")||rd_profile_path(tmp,L"otp.key.new")||
       !CryptProtectData(&plain,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&enc))return -1;
    HANDLE f=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    int ok=0;
    if(f!=INVALID_HANDLE_VALUE) {
        DWORD n=0;
        ok=WriteFile(f,enc.pbData,enc.cbData,&n,NULL)&&n==enc.cbData&&FlushFileBuffers(f);
        CloseHandle(f);
        ok=ok&&MoveFileExW(tmp,path,MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0));
        if(!ok)DeleteFileW(tmp);
    }
    LocalFree(enc.pbData);
    return ok?0:-1;
}
int rd_otp_enabled(void) {
    secret s={0};
    int rc=read_key(&s);
    SecureZeroMemory(&s,sizeof(s));
    return rc;
}
/* Lock the check and save together, including across simultaneous app instances. */
static int check(const unsigned char *new_key,const char *code,int disable) {
    wchar_t lock[MAX_PATH],path[MAX_PATH];
    if(rd_profile_path(lock,L"otp.lock")||rd_profile_path(path,L"otp.key"))return -1;
    HANDLE f=CreateFileW(lock,GENERIC_WRITE,0,NULL,OPEN_ALWAYS,FILE_FLAG_DELETE_ON_CLOSE,NULL);
    if(f==INVALID_HANDLE_VALUE)return -1;
    secret s={0};
    int rc=-1;
    if(read_key(&s)==(new_key?0:1)) {
        if(new_key)memcpy(s.key,new_key,20);
        uint64_t step=(uint64_t)time(NULL)/30;
        for(int i=-1;i<=1;i++) {
            char expected[7];
            if(step+i<=s.step||rd_otp_value(s.key,step+i,expected))continue;
            unsigned diff=0;
            for(int j=0;j<6;j++)diff|=code[j]^expected[j];
            SecureZeroMemory(expected,sizeof(expected));
            if(!diff) {
                s.step=step+i;
                rc=disable?(DeleteFileW(path)?0:-1):store_key(&s,!new_key);
                break;
            }
        }
    }
    SecureZeroMemory(&s,sizeof(s));CloseHandle(f);
    return rc;
}
int rd_otp_enroll(const unsigned char key[20],const char code[6]){return check(key,code,0);}
int rd_otp_verify(const char code[6]){return check(NULL,code,0);}

static int make_qr(settings *s,const char *id) {
    static const char digits[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    if(BCryptGenRandom(NULL,s->key,20,BCRYPT_USE_SYSTEM_PREFERRED_RNG))return -1;
    unsigned bits=0,n=0,k=0;
    char base[33]={0},uri[192];
    for(int i=0;i<20;i++) {
        bits=(bits<<8)|s->key[i];n+=8;
        while(n>=5){n-=5;base[k++]=digits[(bits>>n)&31];}
    }
    snprintf(uri,sizeof(uri),"otpauth://totp/RemoteDesktop:%s?secret=%s&issuer=RemoteDesktop&digits=6&period=30",id,base);
    unsigned char temp[sizeof(s->qr)];
    int ok=qrcodegen_encodeText(uri,temp,s->qr,qrcodegen_Ecc_MEDIUM,1,10,qrcodegen_Mask_AUTO,true);
    SecureZeroMemory(uri,sizeof(uri));SecureZeroMemory(base,sizeof(base));SecureZeroMemory(temp,sizeof(temp));
    return ok?0:-1;
}
static INT_PTR CALLBACK dialog(HWND win,UINT msg,WPARAM w,LPARAM l) {
    settings *s=(settings*)GetWindowLongPtrW(win,DWLP_USER);
    if(msg==WM_INITDIALOG) {
        s=(settings*)l;
        SetWindowLongPtrW(win,DWLP_USER,l);
        SendDlgItemMessageW(win,1704,EM_SETLIMITTEXT,6,0);
        if(s->existing) {
            ShowWindow(GetDlgItem(win,1701),SW_HIDE);
            SetDlgItemTextW(win,1700,L"Двухфакторная аутентификация включена");
            SetDlgItemTextW(win,1702,L"Для отключения введите новый код из приложения.");
            SetDlgItemTextW(win,IDOK,L"Отключить");
        }
        SetFocus(GetDlgItem(win,1704));
        return FALSE;
    }
    if(!s)return FALSE;
    if(msg==WM_DRAWITEM && w==1701 && !s->existing) {
        DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT*)l;
        RECT r=d->rcItem;
        FillRect(d->hDC,&r,GetStockObject(WHITE_BRUSH));
        int size=qrcodegen_getSize(s->qr);
        int k=min(r.right,r.bottom)/(size+8);
        int left=(r.right-k*size)/2,top=(r.bottom-k*size)/2;
        for(int y=0;y<size;y++)for(int x=0;x<size;x++)if(qrcodegen_getModule(s->qr,x,y))
            PatBlt(d->hDC,left+x*k,top+y*k,k,k,BLACKNESS);
        return TRUE;
    }
    if(msg==WM_CLOSE||(msg==WM_COMMAND&&LOWORD(w)==IDCANCEL)){EndDialog(win,0);return TRUE;}
    if(msg==WM_COMMAND&&LOWORD(w)==IDOK) {
        int n=GetDlgItemTextA(win,1704,s->answer,7);
        SetDlgItemTextW(win,1704,L"");
        if(n==6 && strspn(s->answer,"0123456789")==6 &&
           (s->remote||!check(s->existing?NULL:s->key,s->answer,s->existing)))EndDialog(win,1);
        else {
            MessageBoxW(win,L"Проверьте код и время на устройстве. Для повторного входа дождитесь нового кода.",
                L"Не удалось подтвердить код",MB_OK|MB_ICONWARNING);
            SetFocus(GetDlgItem(win,1704));
        }
        return TRUE;
    }
    return FALSE;
}
int rd_otp_configure(HWND owner,const char *id) {
    settings s={.existing=rd_otp_enabled()};
    int rc=-1;
    if(s.existing>=0 && (s.existing||!make_qr(&s,id)))
        rc=(int)DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(109),owner,dialog,(LPARAM)&s);
    SecureZeroMemory(&s,sizeof(s));
    return rc;
}
int rd_otp_prompt(HWND owner,char code[7]) {
    settings s={.remote=1};
    int ok=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(110),owner,dialog,(LPARAM)&s)==1;
    if(ok)memcpy(code,s.answer,7);
    SecureZeroMemory(&s,sizeof(s));
    return ok?0:-1;
}
