#include "rd_devices.h"
#include "rd_local.h"
#include "rd_identity.h"
#include "rd_catalog.h"
#include <stdio.h>
#include <string.h>
#define CHECK(v) do{if(!(v)){fprintf(stderr,"%s failed at %d\n",#v,__LINE__);return 1;}}while(0)

int main(void){
    wchar_t temp[MAX_PATH],dir[MAX_PATH],sub[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH,temp)&&GetTempFileNameW(temp,L"rdD",0,dir));
    CHECK(DeleteFileW(dir)&&CreateDirectoryW(dir,NULL));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA",dir));
    rd_trust s;
    CHECK(!rd_trust_read(&s)&&s.count==0&&!s.advertise&&!s.listed_only);
    unsigned char channel[32]={1,2,3},other[32]={9},frame[RD_PROOF_BYTES],anonymous=0;
    rd_device viewer;
    CHECK(!rd_check_device(channel,&anonymous,1,&viewer)&&viewer.mask==RD_DEVICE_RIGHTS);
    CHECK(!rd_device_proof(channel,frame));
    CHECK(rd_check_device(channel,frame,sizeof(frame),&viewer)==0);
    wchar_t name[48],again[48];
    rd_key_label(viewer.key,name);
    CHECK(!rd_device_self(again)&&wcslen(again)==39&&!wcscmp(name,again));
    CHECK(rd_check_device(other,frame,sizeof(frame),&viewer)<0);
    CHECK(rd_check_device(channel,frame,sizeof(frame)-1,&viewer)<0);
    CHECK(!rd_check_device(channel,frame,sizeof(frame),&viewer));
    wcscpy(viewer.name,L"Ноутбук");
    viewer.mask=1;s.devices[0]=viewer;s.advertise=s.count=s.listed_only=1;
    CHECK(!rd_trust_write(&s));
    CHECK(rd_check_device(channel,&anonymous,1,&viewer)<0);
    CHECK(rd_check_device(channel,frame,sizeof(frame),&viewer)==1&&viewer.mask==1&&!wcscmp(viewer.name,L"Ноутбук"));
    s.devices[0].mask=5;
    CHECK(rd_trust_write(&s)!=0);
    s.devices[0].mask=0;CHECK(rd_trust_write(&s)!=0);
    s.listed_only=0;
    CHECK(!rd_trust_write(&s)&&rd_check_device(channel,frame,sizeof(frame),&viewer)==-2);
    s.listed_only=1;
    s.count=0;CHECK(rd_trust_write(&s)!=0);
    s.listed_only=0;
    CHECK(!rd_trust_write(&s)&&!rd_check_device(channel,frame,sizeof(frame),&viewer));
    rd_dav creds={"https://example.test/cloud/","person","application-password-example",1},got={0};
    CHECK(!rd_secret_save(L"webdav.dat",&creds,sizeof(creds)));
    char disk[4096];size_t n=0;
    CHECK(!rd_local_read(L"webdav.dat",disk,sizeof(disk),&n)&&n>sizeof(creds));
    for(size_t i=0;i+strlen(creds.secret)<=n;i++)CHECK(memcmp(disk+i,creds.secret,strlen(creds.secret)));
    CHECK(!rd_secret_load(L"webdav.dat",&got,sizeof(got))&&!memcmp(&creds,&got,sizeof(got)));
    CHECK(!rd_local_delete(L"devices.dat")&&!rd_local_delete(L"viewer.key")&&!rd_local_delete(L"webdav.dat"));
    swprintf(sub,MAX_PATH,L"%ls\\RemoteDesktop",dir);
    CHECK(RemoveDirectoryW(sub)&&RemoveDirectoryW(dir));
    puts("Windows trust profiles, channel binding, strict admission, revocation and DPAPI round trips passed.");
    return 0;
}
