#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
int rd_visible_labels(HWND,DWORD,RECT,int,int,const char *,volatile LONG *,char *,size_t);
static HWND window;
static HDESK desktop;
static char labels[64000],matches[64000],invisible[64000];
static DWORD WINAPI inspect(void *arg){
    (void)arg;
    if(!SetThreadDesktop(desktop))return 1;
    volatile LONG cancel=0;
    RECT bounds={0,0,1100,850};
    DWORD pid=GetCurrentProcessId();
    if(rd_visible_labels(window,pid,bounds,1100,850,NULL,&cancel,labels,sizeof(labels))||
       rd_visible_labels(window,pid,bounds,1100,850,"apply",&cancel,matches,sizeof(matches))||
       rd_visible_labels(window,pid,bounds,1100,850,"private",&cancel,invisible,sizeof(invisible)))return 1;
    return 0;
}
int main(void){
    wchar_t name[64];
    swprintf(name,64,L"RD-Labels-%lu",GetCurrentProcessId());
    desktop=CreateDesktopW(name,NULL,NULL,0,GENERIC_ALL,NULL);
    if(!desktop||!SetThreadDesktop(desktop))return 1;
    window=CreateWindowExW(0,L"STATIC",L"Synthetic window",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
                           40,40,520,380,NULL,NULL,NULL,NULL);
    if(!window)return 1;
    CreateWindowW(L"BUTTON",L"Apply",WS_CHILD|WS_VISIBLE,20,20,200,40,window,NULL,NULL,NULL);
    CreateWindowW(L"STATIC",L"Visible",WS_CHILD|WS_VISIBLE,20,75,200,30,window,NULL,NULL,NULL);
    CreateWindowW(L"STATIC",L"private hidden",WS_CHILD,20,115,200,30,window,NULL,NULL,NULL);
    CreateWindowW(L"EDIT",L"private input",WS_CHILD|WS_VISIBLE,20,160,230,25,window,NULL,NULL,NULL);
    CreateWindowW(L"EDIT",L"private password",WS_CHILD|WS_VISIBLE|ES_PASSWORD,20,200,230,25,window,NULL,NULL,NULL);
    UpdateWindow(window);
    HANDLE job=CreateThread(NULL,0,inspect,NULL,0,NULL);
    if(!job)return 1;
    ULONGLONG until=GetTickCount64()+20000;
    while(MsgWaitForMultipleObjects(1,&job,FALSE,40,QS_ALLINPUT)!=WAIT_OBJECT_0){
        MSG message;
        while(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){
            TranslateMessage(&message);DispatchMessageW(&message);
        }
        if(GetTickCount64()>=until)return 1;
    }
    DWORD result=1;GetExitCodeThread(job,&result);CloseHandle(job);
    DestroyWindow(window);
    printf("Labels: %s\nMatch: %s\n",labels,matches);
    if(result||!strstr(labels,"Apply")||!strstr(labels,"Visible")||strstr(labels,"private")||
        !strstr(matches,"Apply")||strstr(matches,"Visible")||strcmp(invisible,"[]"))return 1;
    puts("Scoped UI Automation with edit exclusions and search passed.");
    return 0;
}
