#pragma once
#include "contract.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mfvirtualcamera.h>
#include <ks.h>
#include <ksmedia.h>
#include <ksproxy.h>
#include <wrl/client.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <deque>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <vector>
#include <algorithm>

namespace veil::systemcam {
using Microsoft::WRL::ComPtr;
inline std::atomic<LONG> living{0};
struct Counted {
    Counted(){++living;}
    ~Counted(){--living;}
    std::atomic<ULONG> refs{1};
};
#define VL_REFS \
    STDMETHODIMP_(ULONG) AddRef() override {return ++refs;} \
    STDMETHODIMP_(ULONG) Release() override {auto n=--refs;if(!n)delete this;return n;}
#define VL_TRY(step) do {HRESULT status_=(step);if(FAILED(status_))return status_;} while(false)
#define VL_OUTPUT(p) do {if(!(p))return E_POINTER;*(p)=nullptr;} while(false)

// The event queue handles synchronization. Never take a state lock across
// a blocking GetEvent: stop and shutdown must still be able to signal it.
#define VL_EVENTS \
    STDMETHODIMP BeginGetEvent(IMFAsyncCallback* cb,IUnknown* context) override {return events->BeginGetEvent(cb,context);} \
    STDMETHODIMP EndGetEvent(IMFAsyncResult* r,IMFMediaEvent** e) override {return events->EndGetEvent(r,e);} \
    STDMETHODIMP GetEvent(DWORD flags,IMFMediaEvent** e) override {return events->GetEvent(flags,e);} \
    STDMETHODIMP QueueEvent(MediaEventType t,REFGUID g,HRESULT hr,const PROPVARIANT* v) override {return events->QueueEventParamVar(t,g,hr,v);}

inline HRESULT mediaType(REFGUID subtype,VideoMode mode,IMFMediaType** result){
    VL_OUTPUT(result);
    if(!mode.valid() || (subtype!=MFVideoFormat_NV12 && subtype!=MFVideoFormat_YUY2))
        return MF_E_INVALIDMEDIATYPE;
    const auto width=mode.width,height=mode.height,rate=mode.fps;
    ComPtr<IMFMediaType> m;
    VL_TRY(MFCreateMediaType(&m));
    const DWORD bytes=subtype==MFVideoFormat_NV12?mode.frameBytes():mode.area()*2;
    VL_TRY(m->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
    VL_TRY(m->SetGUID(MF_MT_SUBTYPE,subtype));
    VL_TRY(m->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
    VL_TRY(m->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT,TRUE));
    VL_TRY(m->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES,TRUE));
    VL_TRY(m->SetUINT32(MF_MT_SAMPLE_SIZE,bytes));
    VL_TRY(m->SetUINT32(MF_MT_DEFAULT_STRIDE,subtype==MFVideoFormat_NV12?width:width*2));
    // Uncompressed UHD video may exceed the optional UINT32 bitrate field.
    const UINT64 bitrate=UINT64(bytes)*8*rate;
    if(bitrate<=MAXDWORD)VL_TRY(m->SetUINT32(MF_MT_AVG_BITRATE,static_cast<UINT32>(bitrate)));
    VL_TRY(MFSetAttributeSize(m.Get(),MF_MT_FRAME_SIZE,width,height));
    VL_TRY(MFSetAttributeRatio(m.Get(),MF_MT_FRAME_RATE,rate,1));
    VL_TRY(MFSetAttributeRatio(m.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1));
    *result=m.Detach();return S_OK;
}
inline HRESULT streamProperties(IMFAttributes* a){
    VL_TRY(a->SetUINT32(MF_DEVICESTREAM_STREAM_ID,0));
    VL_TRY(a->SetGUID(MF_DEVICESTREAM_STREAM_CATEGORY,PINNAME_VIDEO_CAPTURE));
    VL_TRY(a->SetUINT32(MF_DEVICESTREAM_FRAMESERVER_SHARED,1));
    return a->SetUINT32(MF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES,MFFrameSourceTypes_Color);
}
}
