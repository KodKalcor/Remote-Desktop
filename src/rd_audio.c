#define COBJMACROS
#include "rd_audio.h"
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>

#define AUDIO_FRAMES 4096
#define SLOTS 12
struct rd_sound {
    int com;
    IAudioClient *client;
    IAudioCaptureClient *capture;
    WAVEFORMATEX *mix;
    unsigned rate;
    HWAVEOUT player;
    WAVEHDR buffers[SLOTS];
    int16_t samples[SLOTS][AUDIO_FRAMES*2];
};

void rd_sound_close(rd_sound **sound) {
    rd_sound *s=*sound;
    if (!s) return;
    if (s->client) IAudioClient_Stop(s->client);
    if (s->capture) IAudioCaptureClient_Release(s->capture);
    if (s->client) IAudioClient_Release(s->client);
    if (s->mix) CoTaskMemFree(s->mix);
    if (s->com) CoUninitialize();
    if (s->player) {
        waveOutReset(s->player);
        for (int i=0;i<SLOTS;++i)
            if (s->buffers[i].dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(s->player,s->buffers+i,sizeof(WAVEHDR));
        waveOutClose(s->player);
    }
    free(s);
    *sound=NULL;
}

/* WASAPI loopback captures the default render device only. */
rd_sound *rd_sound_open(void) {
    rd_sound *s=calloc(1,sizeof(*s));
    if (!s) return NULL;
    IMMDeviceEnumerator *list=NULL;
    IMMDevice *device=NULL;
    int ok=0;
    HRESULT hr=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) s->com=1;
    else if (hr!=RPC_E_CHANGED_MODE) goto done;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator,NULL,CLSCTX_INPROC_SERVER,
                                &IID_IMMDeviceEnumerator,(void**)&list)) ||
        FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(list,eRender,eConsole,&device)) ||
        FAILED(IMMDevice_Activate(device,&IID_IAudioClient,CLSCTX_ALL,NULL,(void**)&s->client)) ||
        FAILED(IAudioClient_GetMixFormat(s->client,&s->mix))) goto done;
    WAVEFORMATEX *fmt=s->mix;
    unsigned tag=fmt->wFormatTag;
    if (tag==WAVE_FORMAT_EXTENSIBLE && fmt->cbSize>=22)
        tag=((WAVEFORMATEXTENSIBLE *)fmt)->SubFormat.Data1;
    if (!fmt->nChannels || fmt->nChannels>32 || fmt->nSamplesPerSec<8000 ||
        fmt->nSamplesPerSec>192000 || fmt->nBlockAlign!=fmt->nChannels*(fmt->wBitsPerSample/8) ||
        !((tag==WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample==32) ||
          (tag==WAVE_FORMAT_PCM && fmt->wBitsPerSample==16))) goto done;
    s->rate=fmt->nSamplesPerSec;
    if (FAILED(IAudioClient_Initialize(s->client,AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_LOOPBACK,2000000,0,fmt,NULL)) ||
        FAILED(IAudioClient_GetService(s->client,&IID_IAudioCaptureClient,(void**)&s->capture)) ||
        FAILED(IAudioClient_Start(s->client))) goto done;
    ok=1;
done:
    if (device) IMMDevice_Release(device);
    if (list) IMMDeviceEnumerator_Release(list);
    if (!ok) rd_sound_close(&s);
    return s;
}

static int16_t sample(const BYTE *data,int index,int bits) {
    if (bits==16) return ((const int16_t *)data)[index];
    float v=((const float*)data)[index];
    if (v!=v) return 0;
    return v>=1 ? 32767 : v<=-1 ? -32768 : (int16_t)(v*32767);
}

int rd_sound_send(rd_sound *s,rd_connection *peer) {
    if (!s) return 0;
    for (int i=0;i<16;++i) {
        BYTE *data=NULL;
        DWORD flags=0;
        UINT32 frames=0;
        HRESULT hr=IAudioCaptureClient_GetBuffer(s->capture,&data,&frames,&flags,NULL,NULL);
        if (hr==AUDCLNT_S_BUFFER_EMPTY) break;
        if (FAILED(hr)) return -1;
        if (data && !(flags&AUDCLNT_BUFFERFLAGS_SILENT) && peer->queued<262144) {
            unsigned channels=s->mix->nChannels;
            for (unsigned j=0;j<frames;j+=AUDIO_FRAMES) {
                unsigned n=min(frames-j,AUDIO_FRAMES);
                struct {uint32_t rate; int16_t pcm[2*AUDIO_FRAMES];} packet;
                packet.rate=htonl(s->rate);
                for (unsigned k=0;k<n;++k) {
                    unsigned idx=(j+k)*channels;
                    packet.pcm[k*2]=sample(data,idx,s->mix->wBitsPerSample);
                    packet.pcm[k*2+1]=sample(data,idx+(channels>1),s->mix->wBitsPerSample);
                }
                if (rd_connection_send(peer,RD_MSG_SOUND,&packet,4+4*n)) break;
            }
        }
        if (FAILED(IAudioCaptureClient_ReleaseBuffer(s->capture,frames))) return -1;
    }
    return 0;
}

int rd_sound_play(rd_sound **sink,const void *payload,size_t size,int volume) {
    if(volume<0||volume>100)return -1;
    if (!payload || size<8 || (size%4) || size>4+AUDIO_FRAMES*4) return -1;
    uint32_t rate;
    memcpy(&rate,payload,4);
    rate=ntohl(rate);
    if (rate<8000 || rate>192000) return -1;
    rd_sound *s=*sink;
    if (!s) {
        s=calloc(1,sizeof(*s));
        if (!s) return -1;
        WAVEFORMATEX format={WAVE_FORMAT_PCM,2,rate,4*rate,4,16,0};
        if (waveOutOpen(&s->player,WAVE_MAPPER,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) {
            free(s);
            return -1;
        }
        s->rate=rate;
        *sink=s;
    }
    if (s->rate!=rate) return -1;
    for (int i=0;i<SLOTS;++i) {
        WAVEHDR *h=s->buffers+i;
        if (h->dwFlags&WHDR_INQUEUE) continue;
        if (h->dwFlags&WHDR_PREPARED) waveOutUnprepareHeader(s->player,h,sizeof(*h));
        memcpy(s->samples[i],(const BYTE*)payload+4,size-4);
        /* Scale this connection's PCM. Never alter system or device volume. */
        if(volume<100)for(size_t n=0;n<(size-4)/sizeof(int16_t);n++)
            s->samples[i][n]=(int16_t)((int)s->samples[i][n]*volume/100);
        *h=(WAVEHDR){.lpData=(char*)s->samples[i],.dwBufferLength=(DWORD)size-4};
        if (waveOutPrepareHeader(s->player,h,sizeof(*h)) ||
            waveOutWrite(s->player,h,sizeof(*h))) return -1;
        break;
    }
    return 0;
}
