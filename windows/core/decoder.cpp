#include "bus.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>
#include <wmcodecdsp.h>
#include <codecapi.h>
#include <wrl/client.h>
#include <libyuv.h>
#include <mutex>
#include <vector>
#include <memory>
#include <string>

using Microsoft::WRL::ComPtr;
using namespace veil;
#define API extern "C" __declspec(dllexport)
#define TRY(op) do { HRESULT hr0=(op); if(FAILED(hr0)) return hr0; } while(0)

namespace {
Mapping output;
std::mutex publication;
LONG generation = 0;
DWORD preferred=0;
DWORD route=version;
std::wstring allowed;
void updateScope() {
    if(!output.bus)return;
    auto& b=*output.bus;
    b.begin();
    b.enabled=0;b.stamp(0);++b.privacyEpoch;
    b.tag=route;
    b.preferred=preferred;
    wcscpy_s(b.allowed,allowed.c_str());
    b.end();
}

struct Decoder {
    UINT32 w=0,h=0,fps=0,codedW=0,codedH=0;
    LONG stride=0;
    int orient=0;
    ComPtr<IMFTransform> mft;
    ComPtr<IMFSample> target;
    std::vector<uint8_t> temp;
    HRESULT chooseType() {
        target.Reset();
        for (DWORD i=0;;++i) {
            ComPtr<IMFMediaType> mt; GUID subtype{};
            TRY(mft->GetOutputAvailableType(0,i,&mt));
            if(FAILED(mt->GetGUID(MF_MT_SUBTYPE,&subtype)) || subtype!=MFVideoFormat_NV12) continue;
            TRY(MFGetAttributeSize(mt.Get(),MF_MT_FRAME_SIZE,&codedW,&codedH));
            if(!dimensions(codedW,codedH) || codedW<w || codedH<h) return MF_E_INVALIDMEDIATYPE;
            stride = (LONG)MFGetAttributeUINT32(mt.Get(),MF_MT_DEFAULT_STRIDE,codedW);
            if(stride<(LONG)codedW || stride>8192) return E_UNEXPECTED;
            TRY(mft->SetOutputType(0,mt.Get(),0));
            MFT_OUTPUT_STREAM_INFO si{};
            TRY(mft->GetOutputStreamInfo(0,&si));
            if(!(si.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)) {
                ComPtr<IMFMediaBuffer> buf;
                TRY(MFCreateSample(&target));
                auto amount = std::max<DWORD>(si.cbSize,stride*codedH*3/2);
                TRY(MFCreateAlignedMemoryBuffer(amount,MF_64_BYTE_ALIGNMENT,&buf));
                TRY(target->AddBuffer(buf.Get()));
            }
            return S_OK;
        }
    }
    HRESULT init(UINT32 width,UINT32 height,UINT32 frames) {
        w=width; h=height; fps=frames;
        TRY(CoCreateInstance(CLSID_CMSH264DecoderMFT,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&mft)));
        ComPtr<ICodecAPI> api;
        if(SUCCEEDED(mft.As(&api))) {
            // The Microsoft H.264 decoder uses VT_UI4, unlike the encoder.
            VARIANT v{}; v.vt=VT_UI4; v.ulVal=1;
            api->SetValue(&CODECAPI_AVLowLatencyMode,&v);
        }
        ComPtr<IMFAttributes> attrs;
        if(SUCCEEDED(mft->GetAttributes(&attrs))) {
            attrs->SetUINT32(MF_LOW_LATENCY,TRUE);
            attrs->SetUINT32(CODECAPI_AVDecNumWorkerThreads,4);
        }
        ComPtr<IMFMediaType> mt;
        TRY(MFCreateMediaType(&mt));
        TRY(mt->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        TRY(mt->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264));
        TRY(MFSetAttributeSize(mt.Get(),MF_MT_FRAME_SIZE,w,h));
        TRY(MFSetAttributeRatio(mt.Get(),MF_MT_FRAME_RATE,fps,1));
        TRY(mt->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
        TRY(mft->SetInputType(0,mt.Get(),0));
        TRY(chooseType());
        TRY(mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0));
        return mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);
    }
    HRESULT publish(IMFSample* sample,LONG epoch) {
        ComPtr<IMFMediaBuffer> buf;
        TRY(sample->ConvertToContiguousBuffer(&buf));
        const auto n = w*h;
        const bool flip = (orient&4)!=0;
        const int ow = (orient&1)?h:w, oh = (orient&1)?w:h;
        if(flip) temp.resize(n*3/2);
        BYTE* data=nullptr; DWORD len=0;
        TRY(buf->Lock(&data,nullptr,&len));
        if(len < ((DWORD)stride*codedH*3/2)) { buf->Unlock(); return E_UNEXPECTED; }
        int status=0;
        {
            std::lock_guard lock(publication);
            if(output.bus && route!=0 && generation==epoch) {
                auto& b=*output.bus;
                b.begin();
                auto* dst = flip?temp.data():b.planes;
                status=libyuv::NV12ToI420Rotate(data,stride,data+stride*codedH,stride,
                     dst,ow,dst+n,ow/2,dst+n+n/4,ow/2,w,h,libyuv::RotationMode(90*(orient&3)));
                if(!status && flip)
                    status=libyuv::I420Mirror(dst,ow,dst+n,ow/2,dst+n+n/4,ow/2,
                            b.planes,ow,b.planes+n,ow/2,b.planes+n+n/4,ow/2,ow,oh);
                b.tag=route; b.w=ow; b.h=oh; b.enabled=!status; b.fps=fps;
                if(!status)b.stamp();
                b.end();
            }
        }
        buf->Unlock();
        return status?E_FAIL:S_OK;
    }
    HRESULT drain(int& count,LONG epoch) {
        for(int i=0;i<32;i++) {
            MFT_OUTPUT_DATA_BUFFER item{}; DWORD bits=0;
            item.pSample=target.Get();
            if(target) {
                ComPtr<IMFMediaBuffer> out;
                TRY(target->GetBufferByIndex(0,&out));
                TRY(out->SetCurrentLength(0));
            }
            HRESULT hr=mft->ProcessOutput(0,1,&item,&bits);
            if(item.pEvents) item.pEvents->Release();
            ComPtr<IMFSample> owner;
            if(item.pSample && item.pSample!=target.Get()) owner.Attach(item.pSample);
            if(hr==MF_E_TRANSFORM_NEED_MORE_INPUT) return S_OK;
            if(hr==MF_E_TRANSFORM_STREAM_CHANGE) { TRY(chooseType()); continue; }
            if(FAILED(hr)) return hr;
            if(item.pSample) { TRY(publish(item.pSample,epoch)); ++count; }
        }
        return E_UNEXPECTED;
    }
    HRESULT feed(const BYTE* data,int len,LONGLONG us,int flags,int& count,LONG epoch) {
        orient=flags&7;
        ComPtr<IMFSample> sample; ComPtr<IMFMediaBuffer> buf;
        TRY(MFCreateSample(&sample));
        TRY(MFCreateMemoryBuffer(len,&buf));
        BYTE* p=nullptr;
        TRY(buf->Lock(&p,nullptr,nullptr));
        memcpy(p,data,len);
        buf->Unlock();
        TRY(buf->SetCurrentLength(len));
        TRY(sample->AddBuffer(buf.Get()));
        TRY(sample->SetSampleTime(us*10));
        TRY(sample->SetSampleDuration(10000000/fps));
        if(flags&8) sample->SetUINT32(MFSampleExtension_CleanPoint,TRUE);
        HRESULT hr=mft->ProcessInput(0,sample.Get(),0);
        if(hr==MF_E_NOTACCEPTING) {
            TRY(drain(count,epoch)); hr=mft->ProcessInput(0,sample.Get(),0);
        }
        if(FAILED(hr)) return hr;
        return drain(count,epoch);
    }
};
std::unique_ptr<Decoder> decoder;
}
// All decoder calls except blackout run on a single dedicated MTA thread.
API HRESULT vl_start() {
    std::lock_guard lock(publication);
    if(!output.open(true)) return E_ACCESSDENIED;
    updateScope();
    return MFStartup(MF_VERSION, MFSTARTUP_LITE);
}
#ifdef VEILLINK_TEST_BUS
// Only UiTestCore can populate this process-local mapping with a synthetic frame.
API DWORD vl_test_route(){
    std::lock_guard lock(publication);
    if(!output.bus || !output.bus->enabled)return 0;
    return output.bus->tag==version?1:output.bus->tag==systemVersion?2:0;
}
API BOOL vl_test_frame(){
    std::lock_guard lock(publication);
    if(!output.bus)return FALSE;
    auto& b=*output.bus;
    b.begin();
    b.w=1280;b.h=720;b.fps=60;
    memset(b.planes,128,b.w*b.h*3/2);
    b.tag=route;b.enabled=route!=0;b.stamp();
    b.end();
    return TRUE;
}
API DWORD vl_test_preference(){
    std::lock_guard lock(publication);
    return output.bus?output.bus->preferred:UINT32_MAX;
}
#endif
API void vl_prefer(DWORD subtype){
    std::lock_guard lock(publication);
    preferred=subtype;
    if(output.bus){
        output.bus->begin();
        output.bus->preferred=preferred;
        output.bus->end();
    }
}
// Change the camera consumer without resetting the decoder, phone or audio.
// Every change ends any existing publisher, even between adjacent frames.
API HRESULT vl_route(DWORD next){
    if(next>2)return E_INVALIDARG;
    std::lock_guard lock(publication);
    const DWORD tag=next==1?version:next==2?systemVersion:0;
    if(route!=tag){
        route=tag;
        if(route==0 && output.bus)output.bus->clear();
        updateScope();
    }
    return S_OK;
}
API HRESULT vl_target(const wchar_t* path) {
    if(!path || wcslen(path)>=1024)return E_INVALIDARG;
    std::lock_guard lock(publication);
    allowed=path;
    updateScope();
    return S_OK;
}
// A stalled or disconnected phone invalidates every queued frame. Keep
// only an already started, unrestricted Windows device in black standby.
API LONG vl_video_gap() {
    std::lock_guard lock(publication);
    if(output.bus)output.bus->clear(route==systemVersion);
    return ++generation;
}
API LONG vl_black() {
    std::lock_guard lock(publication);
    if(output.bus) output.bus->clear();
    return ++generation;
}
API int vl_video(const BYTE* packet,int len,LONGLONG us,UINT32 w,UINT32 h,UINT32 fps,int flags,LONG epoch) {
    if(!packet || len<4 || len>8*1024*1024 || !dimensions(w,h) || !fps || fps>480 ||
       us<0 || us>INT64_MAX/10) return E_INVALIDARG;
    try {
        if(!decoder || decoder->w!=w || decoder->h!=h || decoder->fps!=fps) {
            if(!(flags&8)) return 0;
            decoder=std::make_unique<Decoder>();
            HRESULT hr=decoder->init(w,h,fps);
            if(FAILED(hr)) { decoder.reset(); return hr; }
        }
        int count=0;
        HRESULT hr=decoder->feed(packet,len,us,flags,count,epoch);
        if(FAILED(hr)) { decoder.reset(); return hr; }
        return count;
    } catch(...) { decoder.reset(); return E_OUTOFMEMORY; }
}
// A WebRTC frame has already been decoded in WebView2. Publish directly into
// the same routable I420 bus. The UI thread holds the source slot until return.
API int vl_web_frame(const BYTE* src,int bytes,int format,int w,int h,int fps,int degrees,LONG epoch) {
    if(!src || !dimensions(w,h) || fps<1 || fps>480 || format<0 || format>2 ||
       degrees<0 || degrees>270 || degrees%90 || (format==2 && degrees))return E_INVALIDARG;
    const int n=w*h;
    if(bytes<(format==2?n*4:n*3/2))return E_INVALIDARG;
    std::lock_guard lock(publication);
    if(epoch!=generation || !output.bus)return 0;
    if(!route)return 1; // Input is live, but the user has disabled output.
    const int ow=degrees%180?h:w, oh=degrees%180?w:h;
    auto& b=*output.bus;
    auto* y=b.planes; auto* u=y+n; auto* v=u+n/4;
    const auto rotate=static_cast<libyuv::RotationMode>(degrees);
    int status=0;
    b.begin();
    if(format==0 && !degrees)memcpy(y,src,n*3/2);
    else if(format==0)status=libyuv::I420Rotate(src,w,src+n,w/2,src+n+n/4,w/2,
        y,ow,u,ow/2,v,ow/2,w,h,rotate);
    else if(format==1)status=libyuv::NV12ToI420Rotate(src,w,src+n,w,y,ow,u,ow/2,v,ow/2,w,h,rotate);
    else status=libyuv::ABGRToI420(src,w*4,y,w,u,w/2,v,w/2,w,h);
    b.tag=route;b.w=ow;b.h=oh;b.enabled=!status;b.fps=fps;
    if(!status)b.stamp();
    b.end();
    return status?E_FAIL:1;
}
API void vl_reset_decoder() { decoder.reset(); }
API void vl_stop() { vl_black(); decoder.reset(); MFShutdown(); }
