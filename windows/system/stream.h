#pragma once
#include "media.h"
#include <emmintrin.h>

namespace veil::systemcam {
// One CPU-backed capture stream. Requests are fulfilled asynchronously at the
// negotiated interval, with at most one frame in preparation.
class Stream final: public IMFMediaStream2, Counted {
    ComPtr<IMFMediaEventQueue> events;
    ComPtr<IMFMediaSource> parent;
    ComPtr<IMFStreamDescriptor> descriptor;
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFVideoSampleAllocator> allocator;
    ComPtr<IMFVideoSampleAllocator> provided;
    std::mutex control,requests;
    std::condition_variable changed;
    std::deque<ComPtr<IUnknown>> pending;
    std::atomic<MF_STREAM_STATE> state{MF_STREAM_STATE_STOPPED};
    std::atomic<bool> closed{false};
    std::thread worker;
    Handle cancel{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    FrameClient client;
    VideoMode mode;
    bool packed=false;

    HRESULT deliver(const Packet& p,BYTE* converted,IUnknown* token,bool first){
        ComPtr<IMFSample> sample;
        VL_TRY(allocator->AllocateSample(&sample));
        ComPtr<IMFMediaBuffer> buffer;
        VL_TRY(sample->GetBufferByIndex(0,&buffer));
        const BYTE* src=p.data();
        const int width=int(mode.width),height=int(mode.height),area=int(mode.area());
        DWORD bytes=mode.frameBytes();
        if(packed){
            // NV12 to packed YUY2. Repeat each chroma row twice.
            for(int y=0;y<height;y++){
                const auto* row=src+y*width;
                const auto* uv=src+area+(y/2)*width;
                auto* dst=converted+2*y*width;
                int x=0;
                for(;x+16<=width;x+=16){
                    const auto luma=_mm_loadu_si128(reinterpret_cast<const __m128i*>(row+x));
                    const auto chroma=_mm_loadu_si128(reinterpret_cast<const __m128i*>(uv+x));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+2*x),_mm_unpacklo_epi8(luma,chroma));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+2*x+16),_mm_unpackhi_epi8(luma,chroma));
                }
                for(;x<width;++x){dst[2*x]=row[x];dst[2*x+1]=uv[x];}
            }
            src=converted;bytes=2*area;
        }
        ComPtr<IMF2DBuffer> image;
        if(SUCCEEDED(buffer.As(&image))){
            VL_TRY(image->ContiguousCopyFrom(src,bytes));
        }else{
            BYTE* ptr=nullptr;DWORD length=0;
            VL_TRY(buffer->Lock(&ptr,&length,nullptr));
            if(length>=bytes)memcpy(ptr,src,bytes);
            VL_TRY(buffer->Unlock());
            if(length<bytes)return MF_E_BUFFERTOOSMALL;
        }
        VL_TRY(buffer->SetCurrentLength(bytes));
        VL_TRY(sample->SetSampleTime(MFGetSystemTime()));
        VL_TRY(sample->SetSampleDuration(10000000/mode.fps));
        VL_TRY(sample->SetUINT32(MFSampleExtension_CleanPoint,TRUE));
        if(first)VL_TRY(sample->SetUINT32(MFSampleExtension_Discontinuity,TRUE));
        if(token)VL_TRY(sample->SetUnknown(MFSampleExtension_Token,token));
        if(state!=MF_STREAM_STATE_RUNNING)return S_FALSE;
        return events->QueueEventParamUnk(MEMediaSample,GUID_NULL,S_OK,sample.Get());
    }
    void loop() noexcept {
        using namespace std::chrono;
        const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        try{
            Packet packet(mode);
            std::vector<BYTE> converted(packed?2*mode.area():0);
            // High rates need sub-10 ms deadlines. Use a cancellable one-shot
            // timer on this worker only, without changing global timer resolution.
            Handle clock{CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                TIMER_MODIFY_STATE|SYNCHRONIZE)};
            bool first=true;
            auto next=steady_clock::now();
            auto period=nanoseconds(1000000000/mode.fps);
            for(;;){
                ComPtr<IUnknown> token;
                {
                    std::unique_lock lock(requests);
                    changed.wait(lock,[this]{return !pending.empty()||state!=MF_STREAM_STATE_RUNNING;});
                    if(state!=MF_STREAM_STATE_RUNNING)break;
                    token=std::move(pending.front());pending.pop_front();
                }
                const auto delay=duration_cast<nanoseconds>(next-steady_clock::now()).count();
                if(delay>0){
                    LARGE_INTEGER due{};due.QuadPart=-((delay+99)/100);
                    if(clock.valid() && SetWaitableTimer(clock.h,&due,0,nullptr,nullptr,FALSE)){
                        HANDLE handles[]{cancel.h,clock.h};
                        if(WaitForMultipleObjects(2,handles,FALSE,INFINITE)!=WAIT_OBJECT_0+1)break;
                    }else{
                        std::unique_lock lock(requests);
                        if(changed.wait_until(lock,next,[this]{return state!=MF_STREAM_STATE_RUNNING;}))break;
                    }
                }
                if(state!=MF_STREAM_STATE_RUNNING)break;
                auto now=steady_clock::now();
                next+=period;
                if(next<=now)next=now+period;
                client.fetch(packet,cancel.h);
                if(state!=MF_STREAM_STATE_RUNNING)break;
                HRESULT hr=deliver(packet,converted.data(),token.Get(),first);
                if(hr==MF_E_SAMPLEALLOCATOR_EMPTY){
                    std::lock_guard lock(requests);
                    if(state==MF_STREAM_STATE_RUNNING)pending.push_front(std::move(token));
                    continue;
                }
                if(FAILED(hr)){events->QueueEventParamVar(MEError,GUID_NULL,hr,nullptr);break;}
                first=false;
            }
            if(!converted.empty())SecureZeroMemory(converted.data(),converted.size());
        }catch(...){events->QueueEventParamVar(MEError,GUID_NULL,E_OUTOFMEMORY,nullptr);}
        client.reset();
        if(SUCCEEDED(com))CoUninitialize();
    }
    void halt(MF_STREAM_STATE next) noexcept {
        {
            std::lock_guard lock(requests);
            state=next;pending.clear();
        }
        SetEvent(cancel.h);changed.notify_all();
        if(worker.joinable())worker.join();
        if(allocator){allocator->UninitializeSampleAllocator();allocator.Reset();}
    }
    HRESULT resume(IMFMediaType* media){
        GUID format{};UINT32 w=0,h=0,n=0,d=0;
        VL_TRY(media->GetGUID(MF_MT_SUBTYPE,&format));
        VL_TRY(MFGetAttributeSize(media,MF_MT_FRAME_SIZE,&w,&h));
        VL_TRY(MFGetAttributeRatio(media,MF_MT_FRAME_RATE,&n,&d));
        if(w!=mode.width||h!=mode.height||!d||n!=UINT64(mode.fps)*d||
           (format!=MFVideoFormat_NV12 && format!=MFVideoFormat_YUY2))return MF_E_INVALIDMEDIATYPE;
        halt(MF_STREAM_STATE_STOPPED);
        ComPtr<IMFMediaTypeHandler> handler;
        VL_TRY(descriptor->GetMediaTypeHandler(&handler));
        VL_TRY(handler->SetCurrentMediaType(media));
        allocator=provided;
        if(!allocator)VL_TRY(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&allocator)));
        VL_TRY(allocator->InitializeSampleAllocator(mode.area()>1920*1080?4:8,media));
        packed=(format==MFVideoFormat_YUY2);
        ResetEvent(cancel.h);
        state=MF_STREAM_STATE_RUNNING;
        try{worker=std::thread(&Stream::loop,this);}
        catch(...){halt(MF_STREAM_STATE_STOPPED);return E_OUTOFMEMORY;}
        return S_OK;
    }
public:
    VL_REFS
    VL_EVENTS
    ~Stream(){halt(MF_STREAM_STATE_STOPPED);}
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        VL_OUTPUT(out);
        if(id!=IID_IUnknown && id!=__uuidof(IMFMediaEventGenerator) &&
           id!=__uuidof(IMFMediaStream) && id!=__uuidof(IMFMediaStream2))return E_NOINTERFACE;
        *out=static_cast<IMFMediaStream2*>(this);AddRef();return S_OK;
    }
    HRESULT init(const GUID& channel,VideoMode selected){
        if(!selected.valid())return MF_E_INVALIDMEDIATYPE;
        if(!cancel.valid())return E_OUTOFMEMORY;
        client.configure(channel);mode=selected;
        VL_TRY(MFCreateEventQueue(&events));
        VL_TRY(MFCreateAttributes(&attributes,4));
        VL_TRY(streamProperties(attributes.Get()));
        ComPtr<IMFMediaType> nv,yuy;
        VL_TRY(mediaType(MFVideoFormat_NV12,mode,&nv));
        VL_TRY(mediaType(MFVideoFormat_YUY2,mode,&yuy));
        IMFMediaType* types[]{nv.Get(),yuy.Get()};
        VL_TRY(MFCreateStreamDescriptor(0,2,types,&descriptor));
        VL_TRY(streamProperties(descriptor.Get()));
        ComPtr<IMFMediaTypeHandler> handler;
        VL_TRY(descriptor->GetMediaTypeHandler(&handler));
        return handler->SetCurrentMediaType(nv.Get());
    }
    void attach(IMFMediaSource* source){parent=source;}
    HRESULT start(IMFMediaType* media){
        std::lock_guard lock(control);
        if(closed)return MF_E_SHUTDOWN;
        VL_TRY(resume(media));
        return events->QueueEventParamVar(MEStreamStarted,GUID_NULL,S_OK,nullptr);
    }
    HRESULT stop(){
        std::lock_guard lock(control);
        if(closed)return MF_E_SHUTDOWN;
        halt(MF_STREAM_STATE_STOPPED);
        return events->QueueEventParamVar(MEStreamStopped,GUID_NULL,S_OK,nullptr);
    }
    void close(){
        std::lock_guard lock(control);
        if(closed.exchange(true))return;
        halt(MF_STREAM_STATE_STOPPED);
        events->Shutdown();parent.Reset();provided.Reset();
    }
    HRESULT properties(IMFAttributes** out){
        VL_OUTPUT(out);
        return closed?MF_E_SHUTDOWN:attributes.CopyTo(out);
    }
    HRESULT provide(IUnknown* a){
        std::lock_guard lock(control);
        if(closed)return MF_E_SHUTDOWN;
        if(state==MF_STREAM_STATE_RUNNING)return MF_E_INVALIDREQUEST;
        provided.Reset();
        return a?a->QueryInterface(IID_PPV_ARGS(&provided)):S_OK;
    }
    STDMETHODIMP GetMediaSource(IMFMediaSource** out) override {
        VL_OUTPUT(out);
        std::lock_guard lock(control);
        return closed?MF_E_SHUTDOWN:parent.CopyTo(out);
    }
    STDMETHODIMP GetStreamDescriptor(IMFStreamDescriptor** out) override {
        VL_OUTPUT(out);
        return closed?MF_E_SHUTDOWN:descriptor.CopyTo(out);
    }
    STDMETHODIMP RequestSample(IUnknown* token) override {
        std::lock_guard lock(requests);
        if(closed)return MF_E_SHUTDOWN;
        if(state!=MF_STREAM_STATE_RUNNING)return MF_E_INVALIDREQUEST;
        if(pending.size()>=64)return MF_E_NOTACCEPTING;
        try{pending.emplace_back(token);}catch(...){return E_OUTOFMEMORY;}
        changed.notify_one();return S_OK;
    }
    STDMETHODIMP GetStreamState(MF_STREAM_STATE* out) override {
        if(!out)return E_POINTER;
        if(closed)return MF_E_SHUTDOWN;
        *out=state;return S_OK;
    }
    STDMETHODIMP SetStreamState(MF_STREAM_STATE next) override {
        std::lock_guard lock(control);
        if(closed)return MF_E_SHUTDOWN;
        if(next==state)return S_OK;
        if(next==MF_STREAM_STATE_RUNNING){
            ComPtr<IMFMediaTypeHandler> handler;ComPtr<IMFMediaType> media;
            VL_TRY(descriptor->GetMediaTypeHandler(&handler));
            VL_TRY(handler->GetCurrentMediaType(&media));
            return resume(media.Get());
        }
        if(next==MF_STREAM_STATE_STOPPED || (next==MF_STREAM_STATE_PAUSED && state==MF_STREAM_STATE_RUNNING)){
            halt(next);return S_OK;
        }
        return MF_E_INVALID_STATE_TRANSITION;
    }
};
}
