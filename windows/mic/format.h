#pragma once
#include "../filter/media_types.h"
#include "bus.h"
namespace veil {
struct Format {
    enum class Context { Connection, Configuration };
    static constexpr REFERENCE_TIME interval=100000;
    DWORD size() const {return sizeof(veilmic::Frame)*veilmic::quantum;}
    bool parse(const AM_MEDIA_TYPE* mt,Context=Context::Connection) const {
        if(!mt || mt->majortype!=MEDIATYPE_Audio || mt->subtype!=MEDIASUBTYPE_PCM ||
           mt->formattype!=FORMAT_WaveFormatEx || !mt->pbFormat || mt->cbFormat<sizeof(WAVEFORMATEX))return false;
        auto& w=*reinterpret_cast<const WAVEFORMATEX*>(mt->pbFormat);
        return w.wFormatTag==WAVE_FORMAT_PCM && w.nChannels==2 && w.wBitsPerSample==16 &&
            w.nSamplesPerSec==48000 && w.nAvgBytesPerSec==192000 && w.nBlockAlign==4 && !w.cbSize;
    }
    HRESULT make(AM_MEDIA_TYPE* mt) const {
        *mt={};mt->majortype=MEDIATYPE_Audio;mt->subtype=MEDIASUBTYPE_PCM;
        mt->formattype=FORMAT_WaveFormatEx;mt->bFixedSizeSamples=TRUE;mt->lSampleSize=4;
        auto w=static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
        if(!w)return E_OUTOFMEMORY;
        *w={WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
        mt->pbFormat=reinterpret_cast<BYTE*>(w);mt->cbFormat=sizeof(*w);
        return S_OK;
    }
    HRESULT allocate(AM_MEDIA_TYPE** out) const {
        if(!out)return E_POINTER;
        *out=static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
        if(!*out)return E_OUTOFMEMORY;
        auto hr=make(*out);
        if(FAILED(hr)){CoTaskMemFree(*out);*out=nullptr;}
        return hr;
    }
};
struct CameraLog {template<typename... Args>static void emit(Args...){}};
}
