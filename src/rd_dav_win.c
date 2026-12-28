#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <wchar.h>
#include "rd_catalog.h"

/* Do not delegate a WebDAV credential to a redirect target. Normal system
 * certificate checks apply and no Windows login is offered to the endpoint. */
int rd_win_dav(void *ctx,const rd_dav *account,const char *url,const char *upload,size_t length,
               char *bytes,size_t *received,char etag[192]){
    (void)ctx;
    wchar_t uri[1100],host[256],path[1100],extra[8];
    URL_COMPONENTSW parts={.dwStructSize=sizeof(parts),.lpszHostName=host,.dwHostNameLength=ARRAYSIZE(host),
        .lpszUrlPath=path,.dwUrlPathLength=ARRAYSIZE(path),.lpszExtraInfo=extra,.dwExtraInfoLength=ARRAYSIZE(extra)};
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,url,-1,uri,ARRAYSIZE(uri))||
       !WinHttpCrackUrl(uri,0,0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS||
       !parts.dwHostNameLength||parts.dwExtraInfoLength||!parts.dwUrlPathLength)return 0;
    HINTERNET session=WinHttpOpen(L"Remote Desktop WebDAV/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0),server=NULL,request=NULL;
    DWORD status=0,size=sizeof(status);
    int rc=0;
    ULONGLONG until=GetTickCount64()+35000;
    char auth[640]={0};
    wchar_t headers[1100]={0};
    *received=0;
    if(!session||!WinHttpSetTimeouts(session,7000,8000,10000,12000))goto done;
    server=WinHttpConnect(session,host,parts.nPort,0);
    if(!server)goto done;
    request=WinHttpOpenRequest(server,upload?L"PUT":L"GET",path,NULL,WINHTTP_NO_REFERER,
                WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH);
    DWORD disable=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(!request||!WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable))||
       rd_dav_basic(account,auth))goto done;
    if(upload){
        int n=swprintf(headers,ARRAYSIZE(headers),L"Authorization: %hs\r\nContent-Type: application/json\r\n%ls: %hs\r\n",
                       auth,etag[0]=='*'?L"If-None-Match":L"If-Match",etag);
        if(n<=0)goto done;
    }else if(swprintf(headers,ARRAYSIZE(headers),L"Authorization: %hs\r\n",auth)<=0)goto done;
    if(!WinHttpSendRequest(request,headers,(DWORD)-1,(LPVOID)upload,(DWORD)length,(DWORD)length,0)||
       !WinHttpReceiveResponse(request,NULL)||
       !WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&size,NULL))goto done;
    if(upload||status!=200){rc=(int)status;goto done;}
    wchar_t tag[192];
    size=sizeof(tag);
    if(WinHttpQueryHeaders(request,WINHTTP_QUERY_ETAG,NULL,tag,&size,NULL)){
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,tag,-1,etag,192,NULL,NULL))etag[0]=0;
    }
    while(GetTickCount64()<until){
        DWORD count=0;
        if(!WinHttpReadData(request,bytes+*received,(DWORD)min(65536,RD_DAV_LIMIT+1-*received),&count))goto done;
        if(!count){rc=200;break;}
        *received+=count;
        if(*received>RD_DAV_LIMIT){rc=413;break;}
    }
done:
    SecureZeroMemory(auth,sizeof(auth));
    SecureZeroMemory(headers,sizeof(headers));
    if(request)WinHttpCloseHandle(request);
    if(server)WinHttpCloseHandle(server);
    if(session)WinHttpCloseHandle(session);
    return rc;
}
