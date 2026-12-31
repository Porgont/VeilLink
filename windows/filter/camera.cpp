#include "formats.h"
#include <wrl/client.h>
#include <ks.h>
#include <ksmedia.h>
#include <ksproxy.h>
#include <chrono>
#include <thread>
#include <mutex>
#include <string>

using Microsoft::WRL::ComPtr;
using namespace veil;
namespace {
const GUID classId={0xb354ceb9,0xe8a3,0x4266,{0xac,0xfd,0x5a,0x57,0x2f,0xbc,0x7f,0x64}};
constexpr wchar_t title[]=L"VeilLink Camera";
HMODULE module=nullptr;
#define CHECK(op) do {HRESULT rc_=(op); if(FAILED(rc_)) return rc_;} while(0)
#define REFS \
    std::atomic<ULONG> refs{1}; \
    STDMETHODIMP_(ULONG) AddRef() override {return ++refs;} \
    STDMETHODIMP_(ULONG) Release() override {auto n=--refs; if(!n) delete this; return n;}

class Pins final : public IEnumPins, Tracked {
    ComPtr<IPin> output;
    bool used=false;
public:
    Pins(IPin* pin,bool skip=false):output(pin),used(skip) {}
    REFS
    STDMETHODIMP QueryInterface(REFIID id,void** p) override {
        if(!p) return E_POINTER;
        *p=nullptr;
        if(id!=IID_IUnknown && id!=IID_IEnumPins) return E_NOINTERFACE;
        *p=(IEnumPins*)this; AddRef(); return S_OK;
    }
    STDMETHODIMP Next(ULONG count,IPin** dst,ULONG* got) override {
        if(!dst || (!got && count!=1)) return E_POINTER;
        if(got) *got=0;
        if(!count) return S_OK;
        if(used) return S_FALSE;
        used=true; output.CopyTo(dst);
        if(got) *got=1;
        return count==1?S_OK:S_FALSE;
    }
    STDMETHODIMP Skip(ULONG n) override {
        if(!n) return S_OK;
        bool before=used; used=true; return n==1 && !before?S_OK:S_FALSE;
    }
    STDMETHODIMP Reset() override {used=false;return S_OK;}
    STDMETHODIMP Clone(IEnumPins** out) override {
        if(!out) return E_POINTER;
        *out=new(std::nothrow) Pins(output.Get(),used);
        return *out?S_OK:E_OUTOFMEMORY;
    }
};

class Capture final : public IPin, public IAMStreamConfig, public IKsPropertySet, public IQualityControl {
    IBaseFilter* owner;
    FrameReader source;
    Format mode;
    ComPtr<IPin> downstream;
    ComPtr<IMemInputPin> input;
    ComPtr<IMemAllocator> alloc;
    Type connection;
    HANDLE quit=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread worker;
    std::atomic<bool> playing{false};
    HRESULT offer(IPin* peer, const AM_MEDIA_TYPE* mt) {
        Format requested;
        if(!requested.parse(mt)) return VFW_E_TYPE_NOT_ACCEPTED;
        ComPtr<IMemInputPin> sink;
        CHECK(peer->QueryInterface(IID_PPV_ARGS(&sink)));
        CHECK(peer->ReceiveConnection(this,mt));
        auto hr=negotiate(sink.Get(),requested);
        if(SUCCEEDED(hr)) hr=connection.copy(*mt);
        if(FAILED(hr)) { peer->Disconnect(); alloc.Reset(); return hr; }
        mode=requested; downstream=peer; input=sink;
        return S_OK;
    }
    HRESULT negotiate(IMemInputPin* sink,const Format& f) {
        if(FAILED(sink->GetAllocator(&alloc)) || !alloc)
            CHECK(CoCreateInstance(CLSID_MemoryAllocator,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&alloc)));
        ALLOCATOR_PROPERTIES want{},actual{};
        if(FAILED(sink->GetAllocatorRequirements(&want))) want={};
        want.cBuffers=std::max<LONG>(want.cBuffers,3);
        want.cbAlign=std::max<LONG>(want.cbAlign,1);
        want.cbBuffer=std::max<LONG>(want.cbBuffer,(LONG)f.size());
        CHECK(alloc->SetProperties(&want,&actual));
        if(actual.cbBuffer<(LONG)f.size()) return E_FAIL;
        return sink->NotifyAllocator(alloc.Get(),FALSE);
    }
    void loop(ComPtr<IReferenceClock> clock,REFERENCE_TIME base) noexcept {
        using namespace std::chrono;
        CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        timeBeginPeriod(1);
        auto next=steady_clock::now(), start=next;
        const auto period=nanoseconds(mode.interval*100);
        REFERENCE_TIME previous=-1;
        try {
            while(WaitForSingleObject(quit,0)==WAIT_TIMEOUT) {
                if(!playing) {
                    WaitForSingleObject(quit,10); next=steady_clock::now(); continue;
                }
                auto now=steady_clock::now();
                if(now<next) {
                    auto ms=duration_cast<milliseconds>(next-now).count();
                    if(ms>0) {WaitForSingleObject(quit,(DWORD)ms);continue;}
                }
                next+=period;
                if(next<now) next=now+period;
                ComPtr<IMediaSample> sample;
                if(FAILED(alloc->GetBuffer(&sample,nullptr,nullptr,0))) break;
                BYTE* buf=nullptr;
                if(FAILED(sample->GetPointer(&buf)) || sample->GetSize()<(LONG)mode.size()) break;
                source.draw(buf,mode);
                sample->SetActualDataLength((LONG)mode.size());
                REFERENCE_TIME t=0;
                if(clock && SUCCEEDED(clock->GetTime(&t))) t-=base;
                else t=duration_cast<nanoseconds>(now-start).count()/100;
                t=std::max<REFERENCE_TIME>(t,previous+1);
                REFERENCE_TIME end=t+mode.interval;
                sample->SetTime(&t,&end);
                sample->SetSyncPoint(TRUE);
                sample->SetPreroll(FALSE);
                sample->SetDiscontinuity(previous<0 || t-previous>mode.interval*2);
                previous=t;
                if(WaitForSingleObject(quit,0)!=WAIT_TIMEOUT) break;
                if(input->Receive(sample.Get())!=S_OK) break;
            }
        } catch(...) {}
        timeEndPeriod(1);
        clock.Reset();
        CoUninitialize();
    }
public:
    explicit Capture(IBaseFilter* filter):owner(filter),mode(source.preferred()) {}
    ~Capture(){ stop(); if(quit) CloseHandle(quit); }
    HRESULT play(IReferenceClock* clock,REFERENCE_TIME base) {
        if(!quit) return E_FAIL;
        if(!alloc) return S_OK;
        playing=true;
        if(worker.joinable()) return S_OK;
        CHECK(alloc->Commit());
        ResetEvent(quit);
        try {worker=std::thread(&Capture::loop,this,ComPtr<IReferenceClock>(clock),base);}
        catch(...) {alloc->Decommit();return E_OUTOFMEMORY;}
        return S_OK;
    }
    void pause(){playing=false;}
    void stop() {
        if(!worker.joinable()) return;
        playing=false;
        SetEvent(quit);
        alloc->Decommit();
        downstream->BeginFlush();
        worker.join();
        downstream->EndFlush();
    }
    STDMETHODIMP_(ULONG) AddRef() override {return owner->AddRef();}
    STDMETHODIMP_(ULONG) Release() override {return owner->Release();}
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id==IID_IUnknown || id==IID_IPin) *out=(IPin*)this;
        else if(id==IID_IAMStreamConfig) *out=(IAMStreamConfig*)this;
        else if(id==IID_IKsPropertySet) *out=(IKsPropertySet*)this;
        else if(id==IID_IQualityControl) *out=(IQualityControl*)this;
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    STDMETHODIMP Connect(IPin* peer,const AM_MEDIA_TYPE* proposed) override {
        if(!peer) return E_POINTER;
        if(downstream) return VFW_E_ALREADY_CONNECTED;
        if(proposed && proposed->pbFormat) return offer(peer,proposed);
        for(auto& f:available(mode)) {
            if(proposed && proposed->subtype!=GUID_NULL && proposed->subtype!=f.subtype()) continue;
            Type mt; CHECK(f.make(&mt));
            if(SUCCEEDED(offer(peer,&mt))) return S_OK;
        }
        return VFW_E_NO_ACCEPTABLE_TYPES;
    }
    STDMETHODIMP ReceiveConnection(IPin*,const AM_MEDIA_TYPE*) override {return VFW_E_INVALID_DIRECTION;}
    STDMETHODIMP Disconnect() override {
        if(worker.joinable()) return VFW_E_NOT_STOPPED;
        if(!downstream)return S_FALSE;
        downstream.Reset();input.Reset();alloc.Reset();freeType(connection);return S_OK;
    }
    STDMETHODIMP ConnectedTo(IPin** out) override {
        if(!out) return E_POINTER;
        *out=nullptr;
        return downstream?downstream.CopyTo(out):VFW_E_NOT_CONNECTED;
    }
    STDMETHODIMP ConnectionMediaType(AM_MEDIA_TYPE* mt) override {
        if(!mt)return E_POINTER;
        if(!downstream) return VFW_E_NOT_CONNECTED;
        Type t;CHECK(t.copy(connection));t.detach(mt);return S_OK;
    }
    STDMETHODIMP QueryPinInfo(PIN_INFO* pi) override {
        if(!pi)return E_POINTER;
        *pi={}; pi->dir=PINDIR_OUTPUT;pi->pFilter=owner;owner->AddRef();
        wcscpy_s(pi->achName,L"Capture");return S_OK;
    }
    STDMETHODIMP QueryDirection(PIN_DIRECTION* d) override {if(!d)return E_POINTER;*d=PINDIR_OUTPUT;return S_OK;}
    STDMETHODIMP QueryId(LPWSTR* name) override {
        if(!name)return E_POINTER;
        *name=(LPWSTR)CoTaskMemAlloc(sizeof(L"Capture"));
        if(!*name)return E_OUTOFMEMORY;
        memcpy(*name,L"Capture",sizeof(L"Capture"));return S_OK;
    }
    STDMETHODIMP QueryAccept(const AM_MEDIA_TYPE* mt) override {Format f;return f.parse(mt)?S_OK:S_FALSE;}
    STDMETHODIMP EnumMediaTypes(IEnumMediaTypes** e) override {
        if(!e)return E_POINTER;
        *e=new(std::nothrow) MediaEnum(available(mode));
        return *e?S_OK:E_OUTOFMEMORY;
    }
    STDMETHODIMP QueryInternalConnections(IPin**,ULONG*) override {return E_NOTIMPL;}
    STDMETHODIMP EndOfStream() override {return E_UNEXPECTED;}
    STDMETHODIMP BeginFlush() override {return E_UNEXPECTED;}
    STDMETHODIMP EndFlush() override {return E_UNEXPECTED;}
    STDMETHODIMP NewSegment(REFERENCE_TIME,REFERENCE_TIME,double) override {return E_UNEXPECTED;}
    STDMETHODIMP SetFormat(AM_MEDIA_TYPE* mt) override {
        if(worker.joinable()) return VFW_E_NOT_STOPPED;
        if(downstream) return VFW_E_ALREADY_CONNECTED;
        Format f;
        if(mt && !f.parse(mt,Format::Context::Configuration)) return VFW_E_INVALIDMEDIATYPE;
        mode=mt?f:source.preferred();return S_OK;
    }
    STDMETHODIMP GetFormat(AM_MEDIA_TYPE** mt) override {return mode.allocate(mt);}
    STDMETHODIMP GetNumberOfCapabilities(int* n,int* size) override {
        if(!n || !size)return E_POINTER;
        *n=(int)available(mode).size();*size=sizeof(VIDEO_STREAM_CONFIG_CAPS);return S_OK;
    }
    STDMETHODIMP GetStreamCaps(int index,AM_MEDIA_TYPE** mt,BYTE* caps) override {
        if(!caps || !mt)return E_POINTER;
        auto list=available(mode);
        if(index<0 || index>=(int)list.size())return S_FALSE;
        auto f=list[index];
        auto& c=*(VIDEO_STREAM_CONFIG_CAPS*)caps;
        c={}; c.guid=FORMAT_VideoInfo;
        c.InputSize=c.MinCroppingSize=c.MaxCroppingSize=c.MinOutputSize=c.MaxOutputSize={f.w,f.h};
        c.CropGranularityX=c.CropGranularityY=c.OutputGranularityX=c.OutputGranularityY=1;
        c.CropAlignX=c.CropAlignY=1;
        c.MinFrameInterval=std::min<REFERENCE_TIME>(83333,mode.interval);
        c.MaxFrameInterval=10000000;
        c.MinBitsPerSecond=(LONG)(f.size()*8);
        c.MaxBitsPerSecond=(LONG)std::min<LONGLONG>(LONG_MAX,f.size()*80000000LL/c.MinFrameInterval);
        return f.allocate(mt);
    }
    STDMETHODIMP Set(REFGUID,DWORD,LPVOID,DWORD,LPVOID,DWORD) override {return E_NOTIMPL;}
    STDMETHODIMP Get(REFGUID set,DWORD id,LPVOID,DWORD,LPVOID data,DWORD len,DWORD* bytes) override {
        if(set!=AMPROPSETID_Pin)return E_PROP_SET_UNSUPPORTED;
        if(id!=AMPROPERTY_PIN_CATEGORY)return E_PROP_ID_UNSUPPORTED;
        if(!data && !bytes)return E_POINTER;
        if(bytes)*bytes=sizeof(GUID);
        if(!data)return S_OK;
        if(len<sizeof(GUID))return E_UNEXPECTED;
        *(GUID*)data=PIN_CATEGORY_CAPTURE;return S_OK;
    }
    STDMETHODIMP QuerySupported(REFGUID set,DWORD id,DWORD* support) override {
        if(set!=AMPROPSETID_Pin)return E_PROP_SET_UNSUPPORTED;
        if(id!=AMPROPERTY_PIN_CATEGORY)return E_PROP_ID_UNSUPPORTED;
        if(support)*support=KSPROPERTY_SUPPORT_GET;return S_OK;
    }
    STDMETHODIMP Notify(IBaseFilter*,Quality) override {return S_OK;}
    STDMETHODIMP SetSink(IQualityControl*) override {return S_OK;}
};

class Camera final : public IBaseFilter, public IAMFilterMiscFlags, public IPersistPropertyBag, Tracked {
    Capture pin{this};
    std::atomic<FILTER_STATE> state{State_Stopped};
    ComPtr<IReferenceClock> clock;
    IFilterGraph* graph=nullptr; // graph owns us
    std::wstring name=title;
public:
    REFS
    ~Camera(){pin.stop();}
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id==IID_IUnknown || id==IID_IBaseFilter || id==IID_IMediaFilter || id==IID_IPersist)
            *out=(IBaseFilter*)this;
        else if(id==IID_IAMFilterMiscFlags)*out=(IAMFilterMiscFlags*)this;
        else if(id==IID_IPersistPropertyBag)*out=(IPersistPropertyBag*)this;
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    STDMETHODIMP GetClassID(CLSID* id) override {if(!id)return E_POINTER;*id=classId;return S_OK;}
    STDMETHODIMP Stop() override {pin.stop();state=State_Stopped;return S_OK;}
    STDMETHODIMP Pause() override {pin.pause();state=State_Paused;return S_OK;}
    STDMETHODIMP Run(REFERENCE_TIME t) override {
        CHECK(pin.play(clock.Get(),t)); state=State_Running;return S_OK;
    }
    STDMETHODIMP GetState(DWORD,FILTER_STATE* out) override {
        if(!out)return E_POINTER;
        *out=state;return state==State_Paused?VFW_S_CANT_CUE:S_OK;
    }
    STDMETHODIMP SetSyncSource(IReferenceClock* c) override {clock=c;return S_OK;}
    STDMETHODIMP GetSyncSource(IReferenceClock** c) override {return c?clock.CopyTo(c):E_POINTER;}
    STDMETHODIMP EnumPins(IEnumPins** out) override {
        if(!out)return E_POINTER;
        *out=new(std::nothrow) Pins(&pin);return *out?S_OK:E_OUTOFMEMORY;
    }
    STDMETHODIMP FindPin(LPCWSTR id,IPin** out) override {
        if(!id || !out)return E_POINTER;
        *out=nullptr;
        if(wcscmp(id,L"Capture") && wcscmp(id,L"0")) return VFW_E_NOT_FOUND;
        *out=&pin;pin.AddRef();return S_OK;
    }
    STDMETHODIMP QueryFilterInfo(FILTER_INFO* fi) override {
        if(!fi)return E_POINTER;
        *fi={}; wcsncpy_s(fi->achName,name.c_str(),_TRUNCATE);
        fi->pGraph=graph;if(graph)graph->AddRef();return S_OK;
    }
    STDMETHODIMP JoinFilterGraph(IFilterGraph* g,LPCWSTR label) override {
        graph=g;name=label?label:title;return S_OK;
    }
    STDMETHODIMP QueryVendorInfo(LPWSTR* out) override {if(out)*out=nullptr;return E_NOTIMPL;}
    STDMETHODIMP_(ULONG) GetMiscFlags() override {return AM_FILTER_MISC_FLAGS_IS_SOURCE;}
    STDMETHODIMP InitNew() override {return S_OK;}
    STDMETHODIMP Load(IPropertyBag*,IErrorLog*) override {return S_OK;}
    STDMETHODIMP Save(IPropertyBag*,BOOL,BOOL) override {return S_OK;}
};

class Factory final : public IClassFactory, Tracked {
public:
    REFS
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id!=IID_IUnknown && id!=IID_IClassFactory)return E_NOINTERFACE;
        *out=(IClassFactory*)this; AddRef();return S_OK;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer,REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(outer)return CLASS_E_NOAGGREGATION;
        auto* camera=new(std::nothrow) Camera;
        if(!camera)return E_OUTOFMEMORY;
        auto hr=camera->QueryInterface(id,out);
        camera->Release();return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {instances+=lock?1:-1;return S_OK;}
};

// The two views in HKCU let a standard user register both camera DLLs.
// Never change an existing camera, the global filter merit, or system settings.
std::wstring keyFor(bool category) {
    wchar_t id[48]{};StringFromGUID2(classId,id,48);
    std::wstring path=L"Software\\Classes\\CLSID\\";
    if(category) path+=L"{860BB310-5D01-11D0-BD3B-00A0C911CE86}\\Instance\\";
    return path+id;
}
HRESULT put(const std::wstring& path,LPCWSTR value,LPCWSTR data) {
    HKEY key{};
    auto rc=RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_WRITE,nullptr,&key,nullptr);
    if(rc!=ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);
    rc=RegSetValueExW(key,value,0,REG_SZ,(const BYTE*)data,DWORD((wcslen(data)+1)*sizeof(wchar_t)));
    RegCloseKey(key);
    return HRESULT_FROM_WIN32(rc);
}
}
extern "C" BOOL WINAPI DllMain(HINSTANCE h,DWORD why,LPVOID){
    if(why==DLL_PROCESS_ATTACH) module=h;
    return TRUE;
}
STDAPI DllGetClassObject(REFCLSID id,REFIID iid,void** pp) {
    if(!pp)return E_POINTER;
    *pp=nullptr;
    if(id!=classId)return CLASS_E_CLASSNOTAVAILABLE;
    auto* f=new(std::nothrow) Factory;
    if(!f)return E_OUTOFMEMORY;
    auto hr=f->QueryInterface(iid,pp);f->Release();return hr;
}
STDAPI DllCanUnloadNow(){return instances==0?S_OK:S_FALSE;}
STDAPI DllRegisterServer(){
    wchar_t file[32768],id[48];
    if(!GetModuleFileNameW(module,file,32768))return HRESULT_FROM_WIN32(GetLastError());
    StringFromGUID2(classId,id,48);
    auto cls=keyFor(false), device=keyFor(true);
    CHECK(put(cls,nullptr,title));
    CHECK(put(cls+L"\\InprocServer32",nullptr,file));
    CHECK(put(cls+L"\\InprocServer32",L"ThreadingModel",L"Both"));
    CHECK(put(device,L"FriendlyName",title));
    return put(device,L"CLSID",id);
}
STDAPI DllUnregisterServer(){
    for(bool device:{true,false}) {
        auto rc=RegDeleteTreeW(HKEY_CURRENT_USER,keyFor(device).c_str());
        if(rc!=ERROR_SUCCESS && rc!=ERROR_FILE_NOT_FOUND && rc!=ERROR_PATH_NOT_FOUND)
            return HRESULT_FROM_WIN32(rc);
    }
    return S_OK;
}
