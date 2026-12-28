/* Windows.Media.Ocr on an owner-approved in-memory image. The OCR interfaces
 * are missing in MinGW. These vtable slots follow the Windows SDK WinRT ABI. */
#define COBJMACROS
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <initguid.h>
#include <windows.graphics.imaging.h>
#include <windows.security.cryptography.h>
#include <asyncinfo.h>
#include <stdlib.h>
#include <wchar.h>
#include <stdint.h>
typedef __x_ABI_CWindows_CSecurity_CCryptography_CICryptographicBufferStatics Buffers;
typedef __x_ABI_CWindows_CStorage_CStreams_CIBuffer Buffer;
typedef __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmapStatics Bitmaps;
typedef __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmap Bitmap;
typedef struct OcrFactory OcrFactory;
typedef struct OcrEngine OcrEngine;
typedef struct Recognition Recognition;
typedef struct OcrText OcrText;
static const IID engine_factory={0x5bffa85a,0x3384,0x3540,{0x99,0x40,0x69,0x91,0x20,0xd4,0x28,0xa8}};
struct OcrFactory { const struct {
    IInspectableVtbl base;
    HRESULT (STDMETHODCALLTYPE *max_size)(OcrFactory *,UINT32 *);
    void *languages,*supported,*by_language;
    HRESULT (STDMETHODCALLTYPE *by_profile)(OcrFactory *,OcrEngine **);
} *lpVtbl; };
struct OcrEngine { const struct {
    IInspectableVtbl base;
    HRESULT (STDMETHODCALLTYPE *recognize)(OcrEngine *,Bitmap *,Recognition **);
} *lpVtbl; };
struct Recognition { const struct {
    IInspectableVtbl base;
    void *set_complete,*get_complete;
    HRESULT (STDMETHODCALLTYPE *result)(Recognition *,OcrText **);
} *lpVtbl; };
struct OcrText { const struct {
    IInspectableVtbl base;
    void *lines,*angle;
    HRESULT (STDMETHODCALLTYPE *read)(OcrText *,HSTRING *);
} *lpVtbl; };
static HRESULT activation(const wchar_t *name,REFIID iid,void **result){
    HSTRING id=NULL;
    HRESULT hr=WindowsCreateString(name,(UINT32)wcslen(name),&id);
    if(SUCCEEDED(hr))hr=RoGetActivationFactory(id,iid,result);
    WindowsDeleteString(id);return hr;
}
#define RELEASE(v) do { if(v)IUnknown_Release((IUnknown *)(v)); } while(0)
#define TRY(call) do { hr=(call); if(FAILED(hr))goto done; } while(0)
/* Runs in a worker. No camera, desktop capture or temporary file access. */
int rd_ocr_bgra(const uint8_t *pixels,int width,int height,char *out,size_t cap){
    if(!pixels||width<1||height<1||width>4096||height>4096||!out||!cap||cap>INT_MAX)return -1;
    *out=0;
    HRESULT hr=RoInitialize(RO_INIT_MULTITHREADED);
    if(FAILED(hr))return -1;
    OcrFactory *factory=NULL;
    OcrEngine *engine=NULL;
    Buffers *buffers=NULL;
    Buffer *source=NULL;
    Bitmaps *bitmaps=NULL;
    Bitmap *image=NULL;
    Recognition *operation=NULL;
    IAsyncInfo *info=NULL;
    OcrText *result=NULL;
    HSTRING text=NULL;
    int rc=-1;
    UINT32 maximum=0;
    TRY(activation(L"Windows.Media.Ocr.OcrEngine",&engine_factory,(void **)&factory));
    TRY(factory->lpVtbl->max_size(factory,&maximum));
    if((unsigned)width>maximum||(unsigned)height>maximum)goto done;
    TRY(factory->lpVtbl->by_profile(factory,&engine));
    if(!engine)goto done;
    TRY(activation(L"Windows.Security.Cryptography.CryptographicBuffer",
        &IID___x_ABI_CWindows_CSecurity_CCryptography_CICryptographicBufferStatics,(void **)&buffers));
    TRY(buffers->lpVtbl->CreateFromByteArray(buffers,(UINT32)width*height*4,(BYTE *)pixels,&source));
    TRY(activation(L"Windows.Graphics.Imaging.SoftwareBitmap",
        &IID___x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmapStatics,(void **)&bitmaps));
    TRY(bitmaps->lpVtbl->CreateCopyFromBuffer(bitmaps,source,BitmapPixelFormat_Bgra8,width,height,&image));
    TRY(engine->lpVtbl->recognize(engine,image,&operation));
    TRY(IUnknown_QueryInterface((IUnknown *)operation,&IID_IAsyncInfo,(void **)&info));
    AsyncStatus status=Started;
    ULONGLONG until=GetTickCount64()+7000;
    while(status==Started){
        TRY(info->lpVtbl->get_Status(info,&status));
        if(status!=Started)break;
        if(GetTickCount64()>=until){info->lpVtbl->Cancel(info);goto done;}
        Sleep(15);
    }
    if(status!=Completed)goto done;
    TRY(operation->lpVtbl->result(operation,&result));
    TRY(result->lpVtbl->read(result,&text));
    UINT32 n=0;
    const wchar_t *s=WindowsGetStringRawBuffer(text,&n);
    if(!n){rc=0;goto done;}
    if(wmemchr(s,0,n))goto done;
    if(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,out,(int)cap,NULL,NULL))rc=0;
done:
    WindowsDeleteString(text);
    RELEASE(result);RELEASE(info);RELEASE(operation);RELEASE(image);RELEASE(bitmaps);
    RELEASE(source);RELEASE(buffers);RELEASE(engine);RELEASE(factory);
    RoUninitialize();
    return rc;
}
