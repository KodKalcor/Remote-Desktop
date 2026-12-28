/* Low-latency Windows Media Foundation transforms. A frame is submitted only
 * when the peer has negotiated decoding. Any unsupported format falls back
 * to the stateless JPEG path; no third-party codecs are downloaded. */
#define COBJMACROS
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include "rd_video.h"
#include <mfapi.h>
#include <mftransform.h>
#include <mferror.h>
#include <icodecapi.h>
#include <codecapi.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef RD_VIDEO_TRACE
#define TRACE(...) fprintf(stderr,__VA_ARGS__)
#else
#define TRACE(...) ((void)0)
#endif
#define RELEASE(x) do { if(x){(x)->lpVtbl->Release(x);(x)=NULL;} } while(0)
#define MB(x) ((UINT32)(x)*1024*1024)
#define RD_GUID_(a,b,c,...) {a,b,c,{__VA_ARGS__}}
#define RD_GUID_EXPAND(value) RD_GUID_(value)
#define RD_GUID(key) RD_GUID_EXPAND(STATIC_CODECAPI_##key)
static const GUID low_latency=RD_GUID(AVLowLatencyMode);
static const GUID bframes=RD_GUID(AVEncMPVDefaultBPictureCount);
static const GUID bitrate=RD_GUID(AVEncCommonMeanBitRate);
static const GUID gop=RD_GUID(AVEncMPVGOPSize);
static const GUID keyframe=RD_GUID(AVEncVideoForceKeyFrame);
static const GUID async_unlock={0xe5666d6b,0x3422,0x4eb6,{0xA4,0x21,0xda,0x7d,0xb1,0xf8,0xe2,0x07}};
typedef struct {
    HRESULT (WINAPI *start)(ULONG,DWORD);
    HRESULT (WINAPI *list)(GUID,UINT32,const MFT_REGISTER_TYPE_INFO*,const MFT_REGISTER_TYPE_INFO*,IMFActivate***,UINT32*);
    HRESULT (WINAPI *type)(IMFMediaType**);
    HRESULT (WINAPI *buffer)(DWORD,IMFMediaBuffer**);
    HRESULT (WINAPI *sample)(IMFSample**);
} mf_api;
static mf_api mf;
static INIT_ONCE loaded=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK load_mf(PINIT_ONCE once,void *arg,void **out){
    (void)once;(void)arg;
    HMODULE h=LoadLibraryExW(L"mfplat.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!h)return TRUE;
    mf_api api={0};
#define METHOD(field,name) do{FARPROC p=GetProcAddress(h,name);if(!p){FreeLibrary(h);return TRUE;}memcpy(&api.field,&p,sizeof(p));}while(0)
    METHOD(start,"MFStartup");METHOD(list,"MFTEnumEx");METHOD(type,"MFCreateMediaType");
    METHOD(buffer,"MFCreateMemoryBuffer");METHOD(sample,"MFCreateSample");
#undef METHOD
    if(FAILED(api.start(MF_VERSION,MFSTARTUP_NOSOCKET))){FreeLibrary(h);return TRUE;}
    mf=api;*out=h;return TRUE;
}
static int startup(void) {
    PVOID h=NULL;InitOnceExecuteOnce(&loaded,load_mf,NULL,&h);return mf.list!=NULL;
}
struct rd_video {
    IMFActivate *activation;
    IMFTransform *codec;
    IMFMediaEventGenerator *events;
    ICodecAPI *settings;
    unsigned format,hw,encode,need,have,frames,co,quality;
    int width,height,fps,stride,padded;
    unsigned char *data;
    size_t capacity;
};
unsigned rd_video_format(const rd_video *v){return v?v->format:0;}
int rd_video_hardware(const rd_video *v){return v&&v->hw;}
void rd_video_close(rd_video **p){
    rd_video *v=*p;
    if(!v)return;
    if(v->codec){
        IMFTransform_ProcessMessage(v->codec,MFT_MESSAGE_COMMAND_FLUSH,0);
        IMFTransform_ProcessMessage(v->codec,MFT_MESSAGE_NOTIFY_END_STREAMING,0);
    }
    RELEASE(v->settings);RELEASE(v->events);RELEASE(v->codec);
    if(v->activation)IMFActivate_ShutdownObject(v->activation);
    RELEASE(v->activation);
    free(v->data);
    if(v->co)CoUninitialize();
    free(v);*p=NULL;
}
static const GUID *subtype(unsigned format){return format==RD_FRAME_FLAG_HEVC?&MFVideoFormat_HEVC:&MFVideoFormat_H264;}
static UINT32 enumerate(unsigned format,int encode,int hardware,IMFActivate ***list){
    MFT_REGISTER_TYPE_INFO type={MFMediaType_Video,*subtype(format)};
    UINT32 n=0;*list=NULL;
    UINT32 flags=MFT_ENUM_FLAG_SORTANDFILTER|(hardware?MFT_ENUM_FLAG_HARDWARE:MFT_ENUM_FLAG_SYNCMFT);
    if(FAILED(mf.list(encode?MFT_CATEGORY_VIDEO_ENCODER:MFT_CATEGORY_VIDEO_DECODER,
        flags,encode?NULL:&type,encode?&type:NULL,list,&n)))return 0;
    return n;
}
static void release_list(IMFActivate **list,UINT32 n){
    for(UINT32 i=0;i<n;i++)RELEASE(list[i]);
    CoTaskMemFree(list);
}
unsigned rd_video_supported(void) {
    if(!startup())return 0;
    HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    unsigned supported=0;
    for(unsigned f=RD_FRAME_FLAG_AVC;f<=RD_FRAME_FLAG_HEVC;f*=2){
        IMFActivate **list=NULL;
        UINT32 n=enumerate(f,0,0,&list);
        if(n)supported|=f;
        release_list(list,n);
    }
    if(SUCCEEDED(hr))CoUninitialize();
    return supported;
}
static void option(rd_video *v,const GUID *key,unsigned value,int boolean) {
    if(!v->settings)return;
    VARIANT setting;VariantInit(&setting);
    if(boolean){V_VT(&setting)=VT_BOOL;V_BOOL(&setting)=value?VARIANT_TRUE:VARIANT_FALSE;}
    else {V_VT(&setting)=VT_UI4;V_UI4(&setting)=value;}
    HRESULT hr=ICodecAPI_SetValue(v->settings,key,&setting);
    if(FAILED(hr))TRACE("option %lx rc=%lx\n",(unsigned long)key->Data1,(unsigned long)hr);
}
static unsigned bits_per_second(const rd_video *v,int quality){
    uint64_t bits=(uint64_t)v->width*v->height*v->fps*(unsigned)(quality+8)/480;
    return (unsigned)max(400000ULL,min(32000000ULL,bits));
}
static IMFMediaType *media_type(rd_video *v,int compressed){
    IMFMediaType *m=NULL;
    if(FAILED(mf.type(&m)))return NULL;
    IMFMediaType_SetGUID(m,&MF_MT_MAJOR_TYPE,&MFMediaType_Video);
    IMFMediaType_SetGUID(m,&MF_MT_SUBTYPE,compressed?subtype(v->format):&MFVideoFormat_NV12);
    IMFMediaType_SetUINT64(m,&MF_MT_FRAME_SIZE,((UINT64)v->width<<32)|v->height);
    IMFMediaType_SetUINT64(m,&MF_MT_FRAME_RATE,((UINT64)v->fps<<32)|1);
    IMFMediaType_SetUINT64(m,&MF_MT_PIXEL_ASPECT_RATIO,((UINT64)1<<32)|1);
    IMFMediaType_SetUINT32(m,&MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);
    if(compressed&&v->encode){
        IMFMediaType_SetUINT32(m,&MF_MT_AVG_BITRATE,bits_per_second(v,v->quality));
        IMFMediaType_SetUINT32(m,&MF_MT_MPEG2_PROFILE,v->format==RD_FRAME_FLAG_HEVC?1:77);
    }
    if(!compressed){
        IMFMediaType_SetUINT32(m,&MF_MT_DEFAULT_STRIDE,v->width);
        IMFMediaType_SetUINT32(m,&MF_MT_SAMPLE_SIZE,v->width*v->height*3/2);
        IMFMediaType_SetUINT32(m,&MF_MT_FIXED_SIZE_SAMPLES,1);
        IMFMediaType_SetUINT32(m,&MF_MT_ALL_SAMPLES_INDEPENDENT,1);
    }
    return m;
}
static int decoder_type(rd_video *v){
    for(DWORD i=0;i<32;i++){
        IMFMediaType *mt=NULL;
        if(FAILED(IMFTransform_GetOutputAvailableType(v->codec,0,i,&mt)))break;
        GUID sub={0};
        IMFMediaType_GetGUID(mt,&MF_MT_SUBTYPE,&sub);
        int ok=0;
        if(IsEqualGUID(&sub,&MFVideoFormat_NV12)){
            UINT64 size=0;UINT32 stride=0;
            IMFMediaType_GetUINT64(mt,&MF_MT_FRAME_SIZE,&size);
            IMFMediaType_GetUINT32(mt,&MF_MT_DEFAULT_STRIDE,&stride);
            int w=(int)(size>>32),h=(int)(size&0xffffffff);
            if(!stride)stride=(unsigned)w;
            if(w>=v->width&&h>=v->height&&w<=v->width+128&&h<=v->height+128&&
               stride>=(unsigned)w&&stride<=RD_MAX_DIM+2048&&
               SUCCEEDED(IMFTransform_SetOutputType(v->codec,0,mt,0))){
                v->stride=(int)stride;v->padded=h;ok=1;
            }
        }
        RELEASE(mt);
        if(ok)return 1;
    }
    return 0;
}
static int configure(rd_video *v) {
    IMFTransform *c=v->codec;
    IMFAttributes *attributes=NULL;
    if(SUCCEEDED(IMFTransform_GetAttributes(c,&attributes))){
        if(v->hw)IMFAttributes_SetUINT32(attributes,&async_unlock,1);
        IMFAttributes_SetUINT32(attributes,&low_latency,1);
        RELEASE(attributes);
    }
    if(v->hw&&FAILED(IMFTransform_QueryInterface(c,&IID_IMFMediaEventGenerator,(void**)&v->events)))return 0;
    IMFTransform_QueryInterface(c,&IID_ICodecAPI,(void**)&v->settings);
    option(v,&low_latency,1,v->encode||v->format==RD_FRAME_FLAG_HEVC);
    if(v->encode){
        option(v,&bframes,0,0);option(v,&gop,(unsigned)v->fps*2,0);
    }
    IMFMediaType *compressed=media_type(v,1),*raw=media_type(v,0);
    int ok=compressed&&raw;
    if(ok&&v->encode){
        ok=SUCCEEDED(IMFTransform_SetOutputType(c,0,compressed,0))&&
           SUCCEEDED(IMFTransform_SetInputType(c,0,raw,0));
    }else if(ok){
        HRESULT set=IMFTransform_SetInputType(c,0,compressed,0);
        ok=SUCCEEDED(set)&&decoder_type(v);
        TRACE("decoder input type=%lx configured=%d\n",(unsigned long)set,ok);
    }
    RELEASE(raw);RELEASE(compressed);
    if(!ok)return 0;
    if(FAILED(IMFTransform_ProcessMessage(c,MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0))||
       FAILED(IMFTransform_ProcessMessage(c,MFT_MESSAGE_NOTIFY_START_OF_STREAM,0)))return 0;
    return 1;
}
static rd_video *open_video(unsigned format,int encode,int hardware,int w,int h,int fps,int q){
    if(!startup())return NULL;
    HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    IMFActivate **list=NULL;
    UINT32 n=enumerate(format,encode,hardware,&list);
    rd_video *v=NULL;
    for(unsigned i=0;i<n;i++){
        v=calloc(1,sizeof(*v));if(!v)break;
        v->encode=encode;v->format=format;v->hw=hardware;
        v->fps=fps;v->width=w;v->height=h;v->quality=q;
        v->activation=list[i];IMFActivate_AddRef(v->activation);
        HRESULT activated=IMFActivate_ActivateObject(v->activation,&IID_IMFTransform,(void**)&v->codec);
        TRACE("format=%u enc=%d hw=%d activation=%lx\n",format,encode,hardware,(unsigned long)activated);
        if(SUCCEEDED(activated)&&configure(v))break;
        rd_video_close(&v);
    }
    release_list(list,n);
    if(v)v->co=SUCCEEDED(hr);
    else if(SUCCEEDED(hr))CoUninitialize();
    return v;
}

static unsigned char clamp8(int a){return (unsigned char)(a<0?0:a>255?255:a);}
static void to_nv12(unsigned char *dst,const unsigned char *src,int w,int h){
    unsigned char *uv=dst+w*h;
    for(int y=0;y<h;y+=2)for(int x=0;x<w;x+=2){
        int r=0,g=0,b=0;
        for(int j=0;j<2;j++)for(int i=0;i<2;i++){
            int pos=(y+j)*w+x+i;
            const unsigned char *p=src+4*pos;
            dst[pos]=(unsigned char)(16+((66*p[2]+129*p[1]+25*p[0]+128)>>8));
            r+=p[2];g+=p[1];b+=p[0];
        }
        *uv++=clamp8(128+((-38*r-74*g+112*b+512)>>10));
        *uv++=clamp8(128+((112*r-94*g-18*b+512)>>10));
    }
}
static void from_nv12(rd_video *v,const unsigned char *src) {
    unsigned char *dst=v->data;
    const unsigned char *uv=src+v->padded*v->stride;
    for(int y=0;y<v->height;y++){
        const unsigned char *chroma=uv+(y/2)*v->stride;
        const unsigned char *luma=src+y*v->stride;
        for(int x=0;x<v->width;x++){
            int u=chroma[x&~1]-128,k=chroma[x|1]-128,c=298*(luma[x]-16)+128;
            *dst++=clamp8((c+516*u)>>8);
            *dst++=clamp8((c-100*u-208*k)>>8);
            *dst++=clamp8((c+409*k)>>8);
            *dst++=255;
        }
    }
}
static int wait_event(rd_video *v,int input) {
    if(!v->events)return 1;
    ULONGLONG until=GetTickCount64()+(v->frames?60:450);
    unsigned *count=input?&v->need:&v->have;
    while(!*count){
        if(GetTickCount64()>until)return 0;
        IMFMediaEvent *event=NULL;
        HRESULT rc=IMFMediaEventGenerator_GetEvent(v->events,MF_EVENT_FLAG_NO_WAIT,&event);
        if(rc==MF_E_NO_EVENTS_AVAILABLE){Sleep(1);continue;}
        if(FAILED(rc))return 0;
        MediaEventType type=0;HRESULT status=0;
        IMFMediaEvent_GetType(event,&type);IMFMediaEvent_GetStatus(event,&status);RELEASE(event);
        if(FAILED(status)||type==MEError)return 0;
        if(type==METransformNeedInput)v->need++;
        if(type==METransformHaveOutput)v->have++;
    }
    --*count;return 1;
}
static IMFSample *make_sample(unsigned size) {
    IMFSample *s=NULL;
    IMFMediaBuffer *buf=NULL;
    if(!size||size>MB(48)||FAILED(mf.sample(&s)))return NULL;
    if(FAILED(mf.buffer(size,&buf))||FAILED(IMFSample_AddBuffer(s,buf)))RELEASE(s);
    RELEASE(buf);return s;
}
static int push(rd_video *v,const unsigned char *data,unsigned length){
    if(!wait_event(v,1))return 0;
    if(v->encode)length=v->width*v->height*3/2;
    static const BYTE delimiter[]={0,0,1,0x46,1,0x50};
    int hevc_input=!v->encode&&v->format==RD_FRAME_FLAG_HEVC;
    IMFSample *s=make_sample(length+(hevc_input?sizeof(delimiter):0));
    if(!s)return 0;
    IMFMediaBuffer *buf=NULL;BYTE *bytes=NULL;
    int ok=0;
    if(SUCCEEDED(IMFSample_GetBufferByIndex(s,0,&buf))&&SUCCEEDED(IMFMediaBuffer_Lock(buf,&bytes,NULL,NULL))){
        if(v->encode)to_nv12(bytes,data,v->width,v->height);
        else {
            memcpy(bytes,data,length);
            /* The Windows HEVC decoder otherwise buffers the last access unit
             * until the next picture. An AUD delimits it even on a still desktop. */
            if(hevc_input){memcpy(bytes+length,delimiter,sizeof(delimiter));length+=sizeof(delimiter);}
        }
        IMFMediaBuffer_Unlock(buf);
        IMFMediaBuffer_SetCurrentLength(buf,length);
        IMFSample_SetSampleDuration(s,10000000/v->fps);
        IMFSample_SetSampleTime(s,(LONGLONG)v->frames*10000000/v->fps);
        if(!v->frames){
            IMFSample_SetUINT32(s,&MFSampleExtension_Discontinuity,TRUE);
            if(v->encode)option(v,&keyframe,1,1);
        }
        HRESULT input=IMFTransform_ProcessInput(v->codec,0,s,0);ok=SUCCEEDED(input);
        if(!ok)TRACE("input failed: %lx\n",(unsigned long)input);
    }
    RELEASE(buf);RELEASE(s);return ok;
}
static int read_sample(rd_video *v,IMFSample *s,unsigned *length){
    IMFMediaBuffer *b=NULL;BYTE *p=NULL;DWORD n=0;int ok=0;
    if(FAILED(IMFSample_ConvertToContiguousBuffer(s,&b)))return 0;
    if(SUCCEEDED(IMFMediaBuffer_Lock(b,&p,NULL,&n))){
        size_t bytes=v->encode?(size_t)n+RD_FRAME_WIRE_HEADER_SIZE:(size_t)v->width*v->height*4;
        if(n&&((v->encode&&bytes<=RD_MAX_PAYLOAD)||
           (!v->encode&&n>=(unsigned)(v->stride*(v->padded+v->height/2))))){
            if(bytes>v->capacity){
                unsigned char *newbuf=realloc(v->data,bytes);
                if(newbuf){v->data=newbuf;v->capacity=bytes;}
            }
            if(bytes<=v->capacity){
                if(v->encode)memcpy(v->data+RD_FRAME_WIRE_HEADER_SIZE,p,n);
                else from_nv12(v,p);
                *length=(unsigned)bytes;ok=1;v->frames++;
            }
        }
        IMFMediaBuffer_Unlock(b);
    }
    RELEASE(b);return ok;
}
static int pull(rd_video *v,unsigned *length){
    if(!wait_event(v,0))return 0;
    for(int attempt=0;attempt<3;attempt++){
        MFT_OUTPUT_STREAM_INFO st={0};
        if(FAILED(IMFTransform_GetOutputStreamInfo(v->codec,0,&st)))return 0;
        MFT_OUTPUT_DATA_BUFFER output={0};
        if(!(st.dwFlags&MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)){
            output.pSample=make_sample(max(st.cbSize,(DWORD)v->width*v->height*2));
            if(!output.pSample)return 0;
        }
        DWORD status=0;
        HRESULT rc=IMFTransform_ProcessOutput(v->codec,0,1,&output,&status);
        RELEASE(output.pEvents);
        int ok=SUCCEEDED(rc)&&output.pSample&&read_sample(v,output.pSample,length);
        if(!ok)TRACE("output status: %lx flags %lx\n",(unsigned long)rc,(unsigned long)st.dwFlags);
        RELEASE(output.pSample);
        if(rc==MF_E_TRANSFORM_STREAM_CHANGE&&!v->encode&&decoder_type(v))continue;
        return ok;
    }
    return 0;
}
static void adjust(rd_video *v,int q) {
    if(q!=(int)v->quality){
        option(v,&bitrate,bits_per_second(v,q),0);v->quality=q;
    }
}
int rd_video_encode(rd_video **v,unsigned mask,const uint8_t *bgra,int w,int h,int fps,int quality,
                    uint32_t seq,uint64_t time_us,const unsigned char **packet,unsigned *bytes){
    if(!mask||!bgra||w<64||h<64||w>RD_MAX_DIM||h>RD_MAX_DIM||(w&1)||(h&1)||fps<1||fps>60)return 0;
    if(*v&&((*v)->width!=w||(*v)->height!=h||!((*v)->format&mask)||(*v)->fps!=fps))rd_video_close(v);
    if(*v){
        adjust(*v,quality);
        if(!push(*v,bgra,0)||!pull(*v,bytes)){rd_video_close(v);return 0;}
    }else{
        for(int hw=1;hw>=0&&!*v;hw--){
            for(unsigned f=RD_FRAME_FLAG_HEVC;f>=RD_FRAME_FLAG_AVC&&!*v;f/=2){
                if(!(mask&f))continue;
                *v=open_video(f,1,hw,w,h,fps,quality);
                if(*v&&(!push(*v,bgra,0)||!pull(*v,bytes)))rd_video_close(v);
            }
        }
    }
    if(!*v)return 0;
    rd_frame_wire_pack((*v)->data,w,h,w*4,RD_FRAME_BGRA32,(*v)->format,seq,time_us,*bytes-RD_FRAME_WIRE_HEADER_SIZE);
    *packet=(*v)->data;return 1;
}
int rd_video_decode(rd_video **v,const void *payload,unsigned bytes,rd_frame_info *info,const unsigned char **bgra){
    rd_frame_wire_info w;
    if(rd_frame_wire_unpack(payload,bytes,&w)||w.width>RD_MAX_DIM||w.height>RD_MAX_DIM||
       w.width<64||w.height<64||(w.width&1)||(w.height&1)||w.stride!=w.width*4||w.format!=RD_FRAME_BGRA32||
       !w.data_size||bytes>RD_MAX_PAYLOAD||(w.flags!=RD_FRAME_FLAG_AVC&&w.flags!=RD_FRAME_FLAG_HEVC))return 0;
    if(*v&&((*v)->width!=(int)w.width||(*v)->height!=(int)w.height||(*v)->format!=w.flags))rd_video_close(v);
    if(!*v)*v=open_video(w.flags,0,0,w.width,w.height,30,0);
    unsigned n=0;
    if(!*v||!push(*v,(const uint8_t*)payload+RD_FRAME_WIRE_HEADER_SIZE,w.data_size)||!pull(*v,&n)){
        rd_video_close(v);return 0;
    }
    *info=(rd_frame_info){.width=w.width,.height=w.height,.stride=w.stride,.format=RD_FRAME_BGRA32,
        .data_size=n,.timestamp_us=w.timestamp_us,.frame_number=w.frame_number};
    *bgra=(*v)->data;return 1;
}
