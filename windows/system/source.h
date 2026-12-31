#pragma once
#include "stream.h"

namespace veil::systemcam {
class Source final: public IMFMediaSourceEx, public IMFGetService, public IKsControl,
                    public IMFSampleAllocatorControl, Counted {
    ComPtr<IMFMediaEventQueue> events;
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFPresentationDescriptor> presentation;
    ComPtr<Stream> stream;
    std::mutex mutex;
    std::atomic<bool> closed{false};
    bool started=false;
public:
    VL_REFS
    VL_EVENTS
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        VL_OUTPUT(out);
        if(id==IID_IUnknown||id==__uuidof(IMFMediaEventGenerator)||id==__uuidof(IMFMediaSource)||
           id==__uuidof(IMFMediaSourceEx))*out=static_cast<IMFMediaSourceEx*>(this);
        else if(id==__uuidof(IMFGetService))*out=static_cast<IMFGetService*>(this);
        else if(id==__uuidof(IKsControl))*out=static_cast<IKsControl*>(this);
        else if(id==__uuidof(IMFSampleAllocatorControl))*out=static_cast<IMFSampleAllocatorControl*>(this);
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    HRESULT init(IMFAttributes* settings){
        VL_TRY(MFCreateAttributes(&attributes,8));
        if(settings)VL_TRY(settings->CopyAllItems(attributes.Get()));
        GUID channel{};
        attributes->GetGUID(channelKey,&channel);
        VideoMode mode;
        auto sizeResult=MFGetAttributeSize(attributes.Get(),sizeKey,&mode.width,&mode.height);
        if(sizeResult==MF_E_ATTRIBUTENOTFOUND)mode=VideoMode{}; // 0.1.4 receiver
        else if(FAILED(sizeResult))return MF_E_INVALIDMEDIATYPE;
        auto rateResult=attributes->GetUINT32(rateKey,&mode.fps);
        if(rateResult==MF_E_ATTRIBUTENOTFOUND)mode.fps=20;
        else if(FAILED(rateResult))return MF_E_INVALIDMEDIATYPE;
        if(!mode.valid())return MF_E_INVALIDMEDIATYPE;
        ComPtr<IMFSensorProfileCollection> profiles;
        ComPtr<IMFSensorProfile> legacy;
        VL_TRY(MFCreateSensorProfileCollection(&profiles));
        VL_TRY(MFCreateSensorProfile(KSCAMERAPROFILE_Legacy,0,nullptr,&legacy));
        VL_TRY(legacy->AddProfileFilter(0,L"((RES==;FRT<=120,1;SUT==))"));
        VL_TRY(profiles->AddProfile(legacy.Get()));
        VL_TRY(attributes->SetUnknown(MF_DEVICEMFT_SENSORPROFILE_COLLECTION,profiles.Get()));
        VL_TRY(MFCreateEventQueue(&events));
        stream.Attach(new Stream);
        VL_TRY(stream->init(channel,mode));
        ComPtr<IMFStreamDescriptor> d;
        VL_TRY(stream->GetStreamDescriptor(&d));
        VL_TRY(MFCreatePresentationDescriptor(1,d.GetAddressOf(),&presentation));
        VL_TRY(presentation->SelectStream(0));
        return S_OK;
    }
    static HRESULT create(IMFAttributes* settings,REFIID id,void** out) noexcept {
        VL_OUTPUT(out);
        try{
            ComPtr<Source> s;s.Attach(new Source);
            VL_TRY(s->init(settings));
            VL_TRY(s->QueryInterface(id,out));
            // All failing initialization paths precede this reference. Shutdown
            // releases it even if the caller still holds a stream pointer.
            s->stream->attach(s.Get());
            return S_OK;
        }catch(...){return E_OUTOFMEMORY;}
    }
    STDMETHODIMP GetCharacteristics(DWORD* flags) override {
        if(!flags)return E_POINTER;
        if(closed)return MF_E_SHUTDOWN;
        *flags=MFMEDIASOURCE_IS_LIVE;return S_OK;
    }
    STDMETHODIMP CreatePresentationDescriptor(IMFPresentationDescriptor** out) override {
        VL_OUTPUT(out);
        std::lock_guard lock(mutex);
        return closed?MF_E_SHUTDOWN:presentation->Clone(out);
    }
    STDMETHODIMP Start(IMFPresentationDescriptor* pd,const GUID* time,const PROPVARIANT* pos) override {
        if(!pd || !pos)return E_INVALIDARG;
        if(time && *time!=GUID_NULL)return MF_E_UNSUPPORTED_TIME_FORMAT;
        std::lock_guard lock(mutex);
        if(closed)return MF_E_SHUTDOWN;
        DWORD count=0,id=0;BOOL selected=FALSE;
        ComPtr<IMFStreamDescriptor> d;
        ComPtr<IMFMediaTypeHandler> h;
        ComPtr<IMFMediaType> type;
        VL_TRY(pd->GetStreamDescriptorCount(&count));
        if(count!=1)return E_INVALIDARG;
        VL_TRY(pd->GetStreamDescriptorByIndex(0,&selected,&d));
        VL_TRY(d->GetStreamIdentifier(&id));
        if(id||!selected)return E_INVALIDARG;
        VL_TRY(d->GetMediaTypeHandler(&h));
        VL_TRY(h->GetCurrentMediaType(&type));
        VL_TRY(events->QueueEventParamUnk(started?MEUpdatedStream:MENewStream,GUID_NULL,S_OK,stream.Get()));
        HRESULT hr=stream->start(type.Get());
        if(FAILED(hr)){events->QueueEventParamVar(MEError,GUID_NULL,hr,nullptr);return hr;}
        started=true;
        PROPVARIANT timestamp{};timestamp.vt=VT_I8;timestamp.hVal.QuadPart=MFGetSystemTime();
        return events->QueueEventParamVar(MESourceStarted,GUID_NULL,S_OK,&timestamp);
    }
    STDMETHODIMP Stop() override {
        std::lock_guard lock(mutex);
        if(closed)return MF_E_SHUTDOWN;
        if(started)VL_TRY(stream->stop());
        started=false;
        return events->QueueEventParamVar(MESourceStopped,GUID_NULL,S_OK,nullptr);
    }
    STDMETHODIMP Pause() override {return closed?MF_E_SHUTDOWN:MF_E_INVALID_STATE_TRANSITION;}
    STDMETHODIMP Shutdown() override {
        std::lock_guard lock(mutex);
        if(closed.exchange(true))return MF_E_SHUTDOWN;
        stream->close();events->Shutdown();
        return S_OK;
    }
    STDMETHODIMP GetSourceAttributes(IMFAttributes** out) override {
        VL_OUTPUT(out);
        return closed?MF_E_SHUTDOWN:attributes.CopyTo(out);
    }
    STDMETHODIMP GetStreamAttributes(DWORD id,IMFAttributes** out) override {
        VL_OUTPUT(out);
        return id?MF_E_INVALIDSTREAMNUMBER:stream->properties(out);
    }
    STDMETHODIMP SetD3DManager(IUnknown*) override {return E_NOTIMPL;}
    STDMETHODIMP GetService(REFGUID,REFIID,void** out) override {
        VL_OUTPUT(out);
        return closed?MF_E_SHUTDOWN:MF_E_UNSUPPORTED_SERVICE;
    }
    STDMETHODIMP KsProperty(PKSPROPERTY,ULONG,LPVOID,ULONG,ULONG* n) override {
        if(n)*n=0;
        return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
    }
    STDMETHODIMP KsMethod(PKSMETHOD,ULONG,LPVOID,ULONG,ULONG* n) override {
        if(n)*n=0;
        return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
    }
    STDMETHODIMP KsEvent(PKSEVENT,ULONG,LPVOID,ULONG,ULONG* n) override {
        if(n)*n=0;
        return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
    }
    STDMETHODIMP SetDefaultAllocator(DWORD id,IUnknown* a) override {
        return id?MF_E_INVALIDSTREAMNUMBER:stream->provide(a);
    }
    STDMETHODIMP GetAllocatorUsage(DWORD id,DWORD* input,MFSampleAllocatorUsage* usage) override {
        if(!input||!usage)return E_POINTER;
        if(closed)return MF_E_SHUTDOWN;
        if(id)return MF_E_INVALIDSTREAMNUMBER;
        *input=0;*usage=MFSampleAllocatorUsage_UsesProvidedAllocator;
        return S_OK;
    }
};
}
