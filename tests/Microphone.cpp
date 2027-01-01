#include "../windows/mic/format.h"
#include "../windows/mic/resample.h"
#include <wrl/client.h>
#include <cstdio>
using namespace veilmic;
using Microsoft::WRL::ComPtr;
STDAPI DllGetClassObject(REFCLSID,REFIID,void**);
#define EXPECT(expr) do{if(!(expr)){printf("failure line %d: %s\n",__LINE__,#expr);return 1;}}while(0)
class Sink final : public IPin,public IMemInputPin {
    std::atomic<ULONG> refs{1};
    REFERENCE_TIME last=-1;
public:
    std::atomic<int> live{0},silent{0},errors{0};
    STDMETHODIMP_(ULONG) AddRef() override{return ++refs;}
    STDMETHODIMP_(ULONG) Release() override{auto n=--refs;if(!n)delete this;return n;}
    STDMETHODIMP QueryInterface(REFIID iid,void** out) override{
        if(!out)return E_POINTER;
        *out=nullptr;
        if(iid==IID_IUnknown || iid==IID_IPin)*out=static_cast<IPin*>(this);
        else if(iid==IID_IMemInputPin)*out=static_cast<IMemInputPin*>(this);
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    STDMETHODIMP ReceiveConnection(IPin*,const AM_MEDIA_TYPE* type) override{return QueryAccept(type);}
    STDMETHODIMP QueryAccept(const AM_MEDIA_TYPE* type) override{
        return veil::Format{}.parse(type)?S_OK:VFW_E_TYPE_NOT_ACCEPTED;
    }
    STDMETHODIMP Receive(IMediaSample* sample) override{
        BYTE* p=nullptr;REFERENCE_TIME a,b;
        if(sample->GetActualDataLength()!=1920 || sample->GetPointer(&p)!=S_OK ||
           sample->GetTime(&a,&b)!=S_OK || a<=last || b-a!=100000){++errors;return E_FAIL;}
        last=a;
        auto f=reinterpret_cast<Frame*>(p);
        bool zero=true,valid=true;
        for(unsigned i=0;i<quantum;i++){
            zero&=!f[i].left && !f[i].right;
            valid&=f[i].left==1234 && f[i].right==-2345;
        }
        if(valid)++live;else if(zero)++silent;else ++errors;
        return S_OK;
    }
    STDMETHODIMP Connect(IPin*,const AM_MEDIA_TYPE*) override{return E_NOTIMPL;}
    STDMETHODIMP Disconnect() override{return S_OK;}
    STDMETHODIMP ConnectedTo(IPin**) override{return E_NOTIMPL;}
    STDMETHODIMP ConnectionMediaType(AM_MEDIA_TYPE*) override{return E_NOTIMPL;}
    STDMETHODIMP QueryPinInfo(PIN_INFO*) override{return E_NOTIMPL;}
    STDMETHODIMP QueryDirection(PIN_DIRECTION* d) override{*d=PINDIR_INPUT;return S_OK;}
    STDMETHODIMP QueryId(LPWSTR*) override{return E_NOTIMPL;}
    STDMETHODIMP EnumMediaTypes(IEnumMediaTypes**) override{return E_NOTIMPL;}
    STDMETHODIMP QueryInternalConnections(IPin**,ULONG*) override{return E_NOTIMPL;}
    STDMETHODIMP EndOfStream() override{return S_OK;}
    STDMETHODIMP BeginFlush() override{return S_OK;}
    STDMETHODIMP EndFlush() override{return S_OK;}
    STDMETHODIMP NewSegment(REFERENCE_TIME,REFERENCE_TIME,double) override{return S_OK;}
    STDMETHODIMP GetAllocator(IMemAllocator**) override{return E_NOTIMPL;}
    STDMETHODIMP GetAllocatorRequirements(ALLOCATOR_PROPERTIES*) override{return E_NOTIMPL;}
    STDMETHODIMP NotifyAllocator(IMemAllocator*,BOOL) override{return S_OK;}
    STDMETHODIMP ReceiveMultiple(IMediaSample**,LONG,LONG*) override{return E_NOTIMPL;}
    STDMETHODIMP ReceiveCanBlock() override{return S_FALSE;}
};
// Exercise the packaged COM server without registering or running it.
int wmain(int argc,wchar_t** argv){
    EXPECT(SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)));
    if(argc==2){
        auto dll=LoadLibraryW(argv[1]);EXPECT(dll);
        auto factoryFn=reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(dll,"DllGetClassObject"));
        EXPECT(factoryFn && GetProcAddress(dll,"DllRegisterServer") && GetProcAddress(dll,"DllUnregisterServer"));
        {
            ComPtr<IClassFactory> cf;ComPtr<IBaseFilter> f;ComPtr<IPin> pin;ComPtr<IAMStreamConfig> cfg;
            EXPECT(factoryFn(filterId,IID_PPV_ARGS(&cf))==S_OK);
            EXPECT(cf->CreateInstance(nullptr,IID_PPV_ARGS(&f))==S_OK);
            EXPECT(f->FindPin(L"Capture",&pin)==S_OK);
            EXPECT(pin.As(&cfg)==S_OK);
            int count=0,size=0;
            EXPECT(cfg->GetNumberOfCapabilities(&count,&size)==S_OK && count==1 && size==sizeof(AUDIO_STREAM_CONFIG_CAPS));
            AUDIO_STREAM_CONFIG_CAPS caps{};AM_MEDIA_TYPE* mt=nullptr;
            EXPECT(cfg->GetStreamCaps(0,&mt,reinterpret_cast<BYTE*>(&caps))==S_OK);
            EXPECT(veil::Format{}.parse(mt) && caps.MaximumChannels==2 && caps.MinimumSampleFrequency==48000);
            veil::freeType(*mt);CoTaskMemFree(mt);
        }
        FreeLibrary(dll);
        puts("PASS packaged DirectShow audio source");
    }
    Converter c;short samples[882];Frame data[quantum];
    for(int i=0;i<441;i++){samples[i*2]=1234;samples[i*2+1]=-2345;}
    auto n=c.convert(samples,147,44100,data);
    EXPECT(n+c.convert(samples+294,294,44100,data+n)==quantum);
    EXPECT(!c.convert(samples,4411,44100,data));
    Writer w;Reader r;Frame out[quantum]{};
    EXPECT(w.start());w.write(data,quantum,GetTickCount64()-500);
    r.read(out);EXPECT(!out[0].left);
    w.write(data,quantum);r.read(out);EXPECT(out[479].right==-2345);
    r.read(out);EXPECT(!out[0].left);w.stop();
    ComPtr<IClassFactory> factory;ComPtr<IBaseFilter> filter;ComPtr<IPin> pin;
    EXPECT(DllGetClassObject(filterId,IID_PPV_ARGS(&factory))==S_OK);
    EXPECT(factory->CreateInstance(nullptr,IID_PPV_ARGS(&filter))==S_OK);
    EXPECT(filter->FindPin(L"Capture",&pin)==S_OK);
    veil::Type mt;EXPECT(veil::Format{}.make(&mt)==S_OK);
    EXPECT(pin->QueryAccept(&mt)==S_OK);
    mt.majortype=MEDIATYPE_Video;EXPECT(pin->QueryAccept(&mt)==S_FALSE);
    ComPtr<Sink> sink;sink.Attach(new Sink);
    EXPECT(pin->Connect(sink.Get(),nullptr)==S_OK);
    EXPECT(filter->Run(0)==S_OK);
    for(int pass=0;pass<2;pass++){
        EXPECT(w.start());int first=sink->live;
        for(int i=0;i<100 && sink->live-first<5;i++){w.write(data,quantum);Sleep(10);}
        EXPECT(sink->live-first>=5);
        w.stop();Sleep(40);int before=sink->live,quiet=sink->silent;
        Sleep(100);EXPECT(sink->live==before && sink->silent>quiet);
    }
    EXPECT(filter->Stop()==S_OK);EXPECT(pin->Disconnect()==S_OK);EXPECT(!sink->errors);
    printf("PASS %zu-bit stereo DirectShow, resampling, silence and reconnect\n",8*sizeof(void*));
    pin.Reset();filter.Reset();factory.Reset();CoUninitialize();return 0;
}
