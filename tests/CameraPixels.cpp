// End-to-end capture without registration. Compile the actual DirectShow filter
// into this test with a private mapping. Never open the user's live camera.
#ifndef VEILLINK_TEST_BUS
#error This test requires a private bus
#endif
#include "../windows/filter/formats.h"
#include <wrl/client.h>
#include <array>
#include <condition_variable>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <mutex>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;
using namespace veil;
STDAPI DllGetClassObject(REFCLSID,REFIID,void**);

namespace {
const CLSID cameraId={0xb354ceb9,0xe8a3,0x4266,{0xac,0xfd,0x5a,0x57,0x2f,0xbc,0x7f,0x64}};
#define EXPECT(cond) do{if(!(cond))throw std::runtime_error(#cond);}while(0)

using Bytes=std::vector<BYTE>;
constexpr int steps=8;
void publish(Bus& bus,int w,int h,int step){
    // Four quadrants of studio-range red, green, blue and white.
    static constexpr BYTE colors[4][3]={{81,90,240},{145,54,34},{41,240,110},{235,128,128}};
    bus.begin();bus.w=w;bus.h=h;bus.fps=60;
    // The final sample is valid input reserved for Windows system mode.
    // A previously attached DirectShow application must still receive black.
    bus.tag=step==7?systemVersion:version;
    bus.enabled=(step>0 && step<6) || step==7;
    if(step==4)wcscpy_s(bus.allowed,L"Z:\\not-the-test.exe");
    else bus.allowed[0]=0;
    auto dst=bus.planes;
    for(int plane=0;plane<3;++plane){
        int width=plane?w/2:w,height=plane?h/2:h;
        for(int y=0;y<height;++y){
            int first=(y>=height/2?2:0)^(step==2?3:0);
            memset(dst,colors[first][plane],width/2);
            memset(dst+width/2,colors[first^1][plane],width-width/2);
            dst+=width;
        }
    }
    bus.tick=GetTickCount()-(step==3?expiryMs+10:0);
    bus.end();
}

class Sink final : public IPin,public IMemInputPin {
    std::atomic<ULONG> refs{1};
    Bus& bus;
    const Format format;
    std::mutex lock;
    std::condition_variable changed;
    int current=0;
    REFERENCE_TIME last=-1;
    bool failed=false;
public:
    std::array<Bytes,steps> packets;
    Sink(Bus& b,Format f):bus(b),format(f){publish(bus,f.w,f.h,0);}
    bool wait(){
        std::unique_lock guard(lock);
        return changed.wait_for(guard,std::chrono::seconds(4),[&]{return failed || current==steps;}) && !failed;
    }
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
        Format actual;
        return actual.parse(type) && actual.subtype()==format.subtype() && actual.w==format.w &&
            actual.h==format.h && actual.interval==format.interval && actual.info2==format.info2 &&
            actual.topDown==format.topDown?S_OK:VFW_E_TYPE_NOT_ACCEPTED;
    }
    STDMETHODIMP Receive(IMediaSample* sample) override{
        std::unique_lock guard(lock);
        try{
            if(current>=steps)return S_FALSE;
            BYTE* ptr=nullptr;
            EXPECT(sample->GetPointer(&ptr)==S_OK && ptr);
            LONG n=sample->GetActualDataLength();
            EXPECT(n>0 && n<=sample->GetSize() && DWORD(n)<=format.size());
            EXPECT(format.pixel->compressed() || DWORD(n)==format.size());
            EXPECT(std::all_of(ptr+n,ptr+format.size(),[](BYTE v){return v==0;}));
            REFERENCE_TIME start=0,end=0;
            EXPECT(sample->GetTime(&start,&end)==S_OK && start>last && end-start==format.interval);
            EXPECT(sample->IsSyncPoint()==S_OK);last=start;
            packets[current].assign(ptr,ptr+n);
            ++current;
            if(current<steps)publish(bus,format.w,format.h,current);
        } catch(const std::exception& ex){
            std::fprintf(stderr,"Sample error: %s\n",ex.what());failed=true;
        }
        changed.notify_one();
        return failed?E_FAIL:current==steps?S_FALSE:S_OK;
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

void capture(IClassFactory* factory,Bus& bus,Format f,bool dump){
    ComPtr<IBaseFilter> filter;
    EXPECT(factory->CreateInstance(nullptr,IID_PPV_ARGS(&filter))==S_OK);
    ComPtr<IPin> pin;
    EXPECT(filter->FindPin(L"Capture",&pin)==S_OK);
    ComPtr<IAMStreamConfig> config;
    EXPECT(pin.As(&config)==S_OK);
    Type type;
    EXPECT(f.make(&type)==S_OK);
    EXPECT(config->SetFormat(&type)==S_OK);
    ComPtr<Sink> sink;
    sink.Attach(new Sink(bus,f));
    EXPECT(pin->Connect(sink.Get(),nullptr)==S_OK);
    EXPECT(FAILED(config->SetFormat(&type)));
    EXPECT(filter->Run(0)==S_OK);
    bool success=sink->wait();
    EXPECT(filter->Stop()==S_OK);
    EXPECT(pin->Disconnect()==S_OK);
    EXPECT(success);
    const auto& p=sink->packets;
    EXPECT(p[0]==p[3] && p[0]==p[4] && p[0]==p[6] && p[0]==p[7]);
    EXPECT(p[0]!=p[1] && p[1]!=p[2] && p[0]!=p[5]);
    if(!f.pixel->compressed())EXPECT(p[1]==p[5]);
    if(dump){
        std::printf("%s %d %d %d %d",f.pixel->name,f.w,f.h,f.topDown?1:0,steps);
        for(const auto& packet:p)std::printf(" %zu",packet.size());
        std::putchar('\n');
        for(const auto& packet:p)EXPECT(std::fwrite(packet.data(),1,packet.size(),stdout)==packet.size());
    }
}

void checkSelfie(){
    auto first=selfieDefault();
    EXPECT(first.w==640 && first.h==480 && first.interval==500000 && first.subtype()==MEDIASUBTYPE_NV12);
    auto modes=selfieModes(first);
    EXPECT(modes.size()==3);
    const GUID formats[]={MEDIASUBTYPE_NV12,videoCode("I420"),MEDIASUBTYPE_YUY2};
    constexpr WORD planes[]={2,3,1};
    for(size_t i=0;i<modes.size();i++){
        auto& f=modes[i];
        EXPECT(f.w==640 && f.h==480 && f.interval==500000 && f.subtype()==formats[i]);
        Type mt;Format parsed;
        EXPECT(f.make(&mt)==S_OK && parsed.parse(&mt));
        EXPECT(parsed.interval==f.interval && parsed.pixel==f.pixel && parsed.size()==f.size());
        const RECT frame{0,0,640,480};
        auto& v=*reinterpret_cast<VIDEOINFOHEADER*>(mt.pbFormat);
        EXPECT(EqualRect(&v.rcSource,&frame) && EqualRect(&v.rcTarget,&frame));
        EXPECT(v.bmiHeader.biPlanes==planes[i] && v.dwBitRate==f.size()*8*20);
        VIDEO_STREAM_CONFIG_CAPS c{};f.describe(c);
        EXPECT(c.MinFrameInterval==500000 && c.MaxFrameInterval==500000);
        EXPECT(c.MinBitsPerSecond==c.MaxBitsPerSecond && c.MinBitsPerSecond==LONG(v.dwBitRate));
        EXPECT(c.CropGranularityX==640 && c.CropGranularityY==480);
        v.bmiHeader.biPlanes=4;
        EXPECT(!parsed.parse(&mt) && !parsed.parse(&mt,Format::Context::Configuration));
        v.bmiHeader.biPlanes=planes[i];
        if(i<2){
            mt.subtype=MEDIASUBTYPE_YUY2;
            EXPECT(!parsed.parse(&mt) && parsed.parse(&mt,Format::Context::Configuration));
            Type corrected;EXPECT(parsed.make(&corrected)==S_OK && parsed.parse(&corrected));
            auto& b=reinterpret_cast<VIDEOINFOHEADER*>(corrected.pbFormat)->bmiHeader;
            EXPECT(b.biPlanes==1 && b.biCompression==MEDIASUBTYPE_YUY2.Data1 && b.biSizeImage==640*480*2);
        }
    }
    std::fprintf(stderr,"Selfie NV12/I420/YUY2, fixed caps and header negotiation passed\n");
}

void test(bool dump){
    checkSelfie();
    Mapping map;
    EXPECT(std::wstring(busName).find(L"Local\\VeilLink.Test.Camera.")==0);
    EXPECT(map.open(true));
    ComPtr<IClassFactory> factory;
    EXPECT(DllGetClassObject(cameraId,IID_PPV_ARGS(&factory))==S_OK);
    int count=0,skipped=0;
    auto check=[&](const PixelSpec& spec,int w,int h,bool topDown=false){
        if(!spec.installed()){++skipped;return;}
        Format f{w,h,166667,&spec,topDown,topDown};
        try{
            capture(factory.Get(),*map.bus,f,dump);++count;
        }catch(const std::exception& ex){
            std::fprintf(stderr,"%s %dx%d: %s\n",spec.name,w,h,ex.what());
            throw;
        }
    };
    for(auto& f:selfieModes(selfieDefault()))capture(factory.Get(),*map.bus,f,dump);
    std::fprintf(stderr,"3 compact camera captures passed at %d bits\n",int(sizeof(void*)*8));
    for(auto& spec:pixelTypes){
        check(spec,256,144);
        if(spec.rgb())check(spec,178,146,true);
    }
    for(auto& spec:aliases)check(spec,256,144);
    std::fprintf(stderr,"%d capture modes passed at %d bits, %d skipped\n",count,int(sizeof(void*)*8),skipped);
}
}

int main(int argc,char** argv){
    bool dump=argc==2 && !strcmp(argv[1],"--packets");
    if(dump)_setmode(_fileno(stdout),_O_BINARY);
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    int rc=0;
    try{test(dump);}catch(const std::exception& ex){std::fprintf(stderr,"Capture failed: %s\n",ex.what());rc=1;}
    CoUninitialize();
    return rc;
}
