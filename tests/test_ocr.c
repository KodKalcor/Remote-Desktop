#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int rd_ocr_bgra(const uint8_t *,int,int,char *,size_t);
int main(void){
    enum { W=880,H=174 };
    BITMAPINFO b={0};b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    b.bmiHeader.biWidth=W;b.bmiHeader.biHeight=-H;
    b.bmiHeader.biPlanes=1;b.bmiHeader.biBitCount=32;
    HDC dc=CreateCompatibleDC(NULL);
    BYTE *data=NULL;
    HBITMAP image=CreateDIBSection(dc,&b,DIB_RGB_COLORS,(void **)&data,NULL,0);
    HFONT font=CreateFontW(-76,0,0,0,600,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Segoe UI");
    if(!image||!data||!dc||!font)return 1;
    HGDIOBJ prev=SelectObject(dc,image),prevfont=SelectObject(dc,font);
    memset(data,255,W*H*4);
    TextOutW(dc,40,30,L"Remote 123456",13);
    GdiFlush();
    for(int i=0;i<W*H;i++)data[i*4+3]=255;
    char text[1024]={0};
    int rc=rd_ocr_bgra(data,W,H,text,sizeof(text));
    SelectObject(dc,prevfont);SelectObject(dc,prev);
    DeleteObject(image);DeleteObject(font);DeleteDC(dc);
    if(rc){puts("Windows OCR language unavailable");return 77;}
    printf("Synthetic OCR result = %s\n",text);
    return !strstr(text,"123456");
}
