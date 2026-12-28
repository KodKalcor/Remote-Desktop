/* Compile the real staging and file replacement routines only in this test
 * executable. No test hooks or fixture download URLs in rd-client. */
#include "../src/rd_updates.c"
int main(void){
    wchar_t root[MAX_PATH],bin[MAX_PATH],stage[MAX_PATH],zip[MAX_PATH],path[MAX_PATH];
    DWORD n=GetCurrentDirectoryW(MAX_PATH,root);
    if(!n||n>=MAX_PATH||!join(bin,root,L"bin")||!join(stage,root,L"stage")||
       !join(zip,stage,ARCHIVE)||!join(path,stage,STAGE_FILE))return 2;
    FILE *probe=new_file(path);
    char text[7]={0};
    if(!probe||fwrite("sample",1,6,probe)!=6||fseek(probe,0,SEEK_SET)||
        fread(text,1,6,probe)!=6||strcmp(text,"sample")||fclose(probe)||new_file(path))return 3;
    if(!join(path,bin,L"rd-mcp.exe"))return 4;
    int lock=GetFileAttributesW(L"test-lock")!=INVALID_FILE_ATTRIBUTES;
    HANDLE h=INVALID_HANDLE_VALUE;
    if(lock){
        h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(h==INVALID_HANDLE_VALUE)return 5;
    }
    FILE *locked=_wfsopen(zip,L"rb",_SH_DENYWR);
    if(!locked)return 6;
    int installed=replace_zip(bin,stage,zip,"0.0.1");
    if(lock)CloseHandle(h);
    fclose(locked);
    if(installed==lock)return 7;
    return 0;
}
