// Run the installed-code path against an unregistered source DLL, with a
// process-local synthetic publisher. No webcams or Windows settings are opened.
#ifndef VEILLINK_TEST_BUS
#error Requires the isolated input mapping
#endif
#include "../windows/system/media.h"
#include "../windows/system/publisher.h"
#include <mfreadwrite.h>
#include <cstdio>
#include <stdexcept>

using namespace veil::systemcam;
namespace {
#define EXPECT(x) do{if(!(x))throw std::runtime_error(#x);}while(false)
#define CHECK(x) do{HRESULT hr_=(x);if(FAILED(hr_)){fprintf(stderr,"line %d HRESULT %08lx\n",__LINE__,hr_);throw std::runtime_error(#x);}}while(false)

void feed(veil::Bus& b,bool portrait,VideoMode native=VideoMode{}){
    int w=portrait?720:int(native.width),h=portrait?1280:int(native.height);
    b.begin();b.tag=veil::systemVersion;b.w=w;b.h=h;b.enabled=1;b.fps=native.fps;
    memset(b.planes,81,w*h);memset(b.planes+w*h,90,w*h/4);memset(b.planes+w*h*5/4,240,w*h/4);
    b.stamp();b.end();
}

struct Reader {
    ComPtr<IMFMediaSource> source;
    ComPtr<IMFSourceReader> reader;
    long long previous=0;
    bool packed=false;
    VideoMode mode;
    void open(IClassFactory* factory,const GUID& channel,bool yuy,VideoMode selected,bool old=false){
        packed=yuy;mode=selected;
        ComPtr<IMFActivate> activate;
        CHECK(factory->CreateInstance(nullptr,IID_PPV_ARGS(&activate)));
        CHECK(activate->SetGUID(channelKey,channel));
        CHECK(activate->SetUINT32(rateKey,mode.fps));
        if(!old)CHECK(MFSetAttributeSize(activate.Get(),sizeKey,mode.width,mode.height));
        CHECK(activate->ActivateObject(IID_PPV_ARGS(&source)));
        ComPtr<IMFMediaSourceEx> ex;CHECK(source.As(&ex));
        ComPtr<IMFAttributes> src,st;CHECK(ex->GetSourceAttributes(&src));
        CHECK(ex->GetStreamAttributes(0,&st));
        GUID id{};CHECK(src->GetGUID(channelKey,&id));EXPECT(id==channel);
        EXPECT(MFGetAttributeUINT32(st.Get(),MF_DEVICESTREAM_FRAMESERVER_SHARED,0)==1);
        ComPtr<IMFSampleAllocatorControl> control;CHECK(source.As(&control));
        MFSampleAllocatorUsage usage{};DWORD index=1;
        CHECK(control->GetAllocatorUsage(0,&index,&usage));
        EXPECT(index==0 && usage==MFSampleAllocatorUsage_UsesProvidedAllocator);
        if(yuy){
            ComPtr<IMFVideoSampleAllocator> alloc;
            CHECK(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&alloc)));
            CHECK(control->SetDefaultAllocator(0,alloc.Get()));
        }
        ComPtr<IMFAttributes> options;CHECK(MFCreateAttributes(&options,2));
        CHECK(options->SetUINT32(MF_SOURCE_READER_DISCONNECT_MEDIASOURCE_ON_SHUTDOWN,TRUE));
        CHECK(options->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS,TRUE));
        CHECK(MFCreateSourceReaderFromMediaSource(source.Get(),options.Get(),&reader));
        ComPtr<IMFMediaType> mt;
        CHECK(reader->GetNativeMediaType(0,packed?1:0,&mt));
        CHECK(mt->GetGUID(MF_MT_SUBTYPE,&id));
        EXPECT(id==(packed?MFVideoFormat_YUY2:MFVideoFormat_NV12));
        UINT32 w=0,h=0,n=0,d=0,bytes=0,stride=0;
        CHECK(MFGetAttributeSize(mt.Get(),MF_MT_FRAME_SIZE,&w,&h));
        CHECK(MFGetAttributeRatio(mt.Get(),MF_MT_FRAME_RATE,&n,&d));
        CHECK(mt->GetUINT32(MF_MT_SAMPLE_SIZE,&bytes));
        CHECK(mt->GetUINT32(MF_MT_DEFAULT_STRIDE,&stride));
        EXPECT(w==mode.width && h==mode.height && n==mode.fps && d==1);
        EXPECT(bytes==(packed?mode.area()*2:mode.frameBytes()) && stride==mode.width*(packed?2:1));
        UINT32 avg=0;
        if(UINT64(bytes)*8*mode.fps>MAXDWORD)EXPECT(FAILED(mt->GetUINT32(MF_MT_AVG_BITRATE,&avg)));
        else{CHECK(mt->GetUINT32(MF_MT_AVG_BITRATE,&avg));EXPECT(avg==bytes*8*mode.fps);}
        CHECK(reader->SetCurrentMediaType(0,nullptr,mt.Get()));
    }
    void check(bool blank,bool portrait){
        const int width=int(mode.width),height=int(mode.height),area=int(mode.area()),frameBytes=int(mode.frameBytes());
        DWORD flags=0;long long time=0,duration=0;ComPtr<IMFSample> sample;
        CHECK(reader->ReadSample(0,0,nullptr,&flags,&time,&sample));
        EXPECT(sample && !(flags&(MF_SOURCE_READERF_ENDOFSTREAM|MF_SOURCE_READERF_ERROR)));
        CHECK(sample->GetSampleDuration(&duration));EXPECT(duration==10000000/mode.fps);
        EXPECT(time>previous);previous=time;
        ComPtr<IMFMediaBuffer> buf;
        CHECK(sample->ConvertToContiguousBuffer(&buf));
        DWORD length=0;BYTE* p=nullptr;
        CHECK(buf->Lock(&p,nullptr,&length));
        struct Unlock {
            IMFMediaBuffer* buffer;
            ~Unlock(){buffer->Unlock();}
        } unlock{buf.Get()};
        const BYTE* v=p;
        EXPECT(length==DWORD(packed?2*area:frameBytes));
        int mid=width*(height/2)+((width/2)&~1),uv=area+width*(height/4)+((width/2)&~1);
        int y=v[packed?2*mid:mid],u=v[packed?mid*2+1:uv],cr=v[packed?mid*2+3:uv+1];
        if(blank){
            EXPECT(y==16 && u==128 && cr==128);
            for(size_t i=0;i<length;++i)
                EXPECT(v[i]==(packed?((i&1)?128:16):(i<area?16:128)));
        }else{
            if(abs(y-81)>1)fprintf(stderr,"Got YUV %d %d %d edge %d\n",y,u,cr,v[0]);
            EXPECT(abs(y-81)<=1 && abs(u-90)<=1 && abs(cr-240)<=1);
            EXPECT(portrait?v[0]==16:v[0]==81);
            if(!portrait){
                EXPECT(v[length-1]==240);
                if(packed)EXPECT(v[length-2]==81);
            }
        }
    }
    ~Reader(){reader.Reset();if(source)source->Shutdown();}
};

void exercise(IClassFactory* factory,veil::Bus& bus,bool yuy,VideoMode mode,bool portrait,bool old=false){
    unsigned rate=mode.fps;
    GUID channel{};CHECK(CoCreateGuid(&channel));
    Publisher output;
    feed(bus,portrait,mode);
    EXPECT(output.open(channel,mode)==State::Ready);
    {
        Publisher duplicate;
        EXPECT(duplicate.open(channel)==State::Busy);
    }
    Reader r;r.open(factory,channel,yuy,mode,old);
    printf("Opened %s %ux%u %u fps, %s input%s\n",yuy?"YUY2":"NV12",mode.width,mode.height,
        rate,portrait?"letterboxed":"native",old?" (0.1.4)":"");
    feed(bus,portrait,mode);r.check(false,portrait);
    const int samples=(rate==120 || (!yuy && rate==60 && (mode.width==1280 || mode.width==3840)))?int(rate):7;
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<samples;i++){
        feed(bus,portrait,mode);r.check(false,portrait);
    }
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
    printf("%d samples in %lldms, %.1f fps, %lu delivered\n",samples,ms,samples*1000.0/std::max(1ll,ms),output.count());
    EXPECT(ms>=((samples-2)*1000/int(rate)) && ms<4000);
    EXPECT(output.status()==State::InUse);
    if(yuy){
        bus.begin();wcscpy_s(bus.allowed,L"restricted");bus.end();
        EXPECT(output.status()==State::Restricted);
    }else{
        bus.clear();feed(bus,portrait);
        EXPECT(output.status()==State::Cut);
    }
    // Discard any samples already queued by the source reader.
    CHECK(r.reader->Flush(0));
    r.check(true,portrait);r.check(true,portrait);
    output.close();
    bus.begin();bus.allowed[0]=0;bus.end();
    bus.clear();
}
// Simulate a landscape phone feeding the portrait profile. Keep a single
// reader and channel open across the gap, just as a face tracker does.
void gap(IClassFactory* factory,veil::Bus& bus,bool packed){
    const VideoMode input{1280,720,30},mode{720,1280,30};
    GUID channel{};CHECK(CoCreateGuid(&channel));
    Publisher output;
    feed(bus,false,input);
    EXPECT(output.open(channel,mode)==State::Ready);
    Reader r;r.open(factory,channel,packed,mode);
    feed(bus,false,input);r.check(false,true);
    EXPECT(output.status()==State::InUse);
    for(uint64_t age:{uint64_t(maxDelay+25),850ull,3700ull,5500ull,3600000ull,(1ull<<32)+10,0ull}){
        bus.begin();
        // A decoder reset disables the pixels even if the tick is recent.
        if(!age)bus.enabled=0;
        bus.stamp(GetTickCount64()-age);bus.end();
        EXPECT(output.status()==State::Waiting);
        CHECK(r.reader->Flush(0));
        r.check(true,true);
        DWORD delivered=output.count();
        r.check(true,true);
        EXPECT(output.count()==delivered);
        feed(bus,false,input);
        CHECK(r.reader->Flush(0));
        r.check(false,true);
        EXPECT(output.status()==State::InUse);
    }
    // Both disconnect and successful authentication drop pending input.
    // A new source may use different dimensions and cadence.
    auto epoch=bus.privacyEpoch;
    for(int i=0;i<3;++i){
        auto inputEpoch=bus.inputEpoch;
        bus.clear(true);
        EXPECT(bus.inputEpoch!=inputEpoch && bus.privacyEpoch==epoch);
        EXPECT(output.status()==State::Waiting);
        CHECK(r.reader->Flush(0));
        r.check(true,true);r.check(true,true);
        bus.clear(true);
        r.check(true,true);
        feed(bus,false,mode);
        CHECK(r.reader->Flush(0));
        r.check(false,false);
        EXPECT(output.status()==State::InUse);
    }
    bus.clear(true);
    EXPECT(output.status()==State::Waiting);
    bus.clear();feed(bus,false,input);
    EXPECT(output.status()==State::Cut);
    CHECK(r.reader->Flush(0));r.check(true,true);
    output.close();bus.clear();
    printf("%s long gaps, clock rollover, black, same-reader reconnect and privacy cut passed\n",packed?"YUY2":"NV12");
}
void test(HMODULE library){
    using Get=HRESULT(WINAPI*)(REFCLSID,REFIID,void**);
    auto entry=reinterpret_cast<Get>(GetProcAddress(library,"DllGetClassObject"));
    EXPECT(entry);
    ComPtr<IClassFactory> factory;
    CHECK(entry(sourceId,IID_PPV_ARGS(&factory)));
    veil::Mapping map;
    EXPECT(std::wstring(veil::busName).find(L"Local\\VeilLink.Test.Camera.")==0);
    EXPECT(map.open(true));
    auto& b=*map.bus;
    GUID id{};CHECK(CoCreateGuid(&id));
    Publisher p;
    EXPECT(p.open(id)==State::NoVideo);
    feed(b,false);
    b.tag=veil::version;EXPECT(p.open(id)==State::NoVideo);
    b.tag=veil::systemVersion;
    b.allowed[0]=L'*';EXPECT(p.open(id)==State::Restricted);
    b.allowed[0]=0;
    b.stamp(GetTickCount64()-veil::expiryMs-1);EXPECT(p.open(id)==State::NoVideo);
    for(auto invalid:{VideoMode{0,480,30},VideoMode{1281,720,30},VideoMode{MAXDWORD,480,30},
                      VideoMode{4096,4096,30},VideoMode{1920,1080,0},VideoMode{1280,720,121},VideoMode{3840,2160,120}}){
        EXPECT(!invalid.valid() && p.open(id,invalid)==State::Error);
        ComPtr<IMFActivate> activate;CHECK(factory->CreateInstance(nullptr,IID_PPV_ARGS(&activate)));
        CHECK(MFSetAttributeSize(activate.Get(),sizeKey,invalid.width,invalid.height));
        CHECK(activate->SetUINT32(rateKey,invalid.fps));
        ComPtr<IMFMediaSource> src;
        EXPECT(activate->ActivateObject(IID_PPV_ARGS(&src))==MF_E_INVALIDMEDIATYPE && !src);
    }
    for(bool packed:{false,true}){
        gap(factory.Get(),b,packed);
        for(UINT32 rate:{20u,30u})exercise(factory.Get(),b,packed,{640,480,rate},rate==20,true);
        for(VideoMode m:{VideoMode{800,600,30},VideoMode{1280,720,60},VideoMode{720,1280,30},
                         VideoMode{1280,960,60},VideoMode{1920,1080,120},VideoMode{1080,1920,60},
                         VideoMode{854,480,50},VideoMode{2560,1440,60},VideoMode{3840,2160,60}}){
            exercise(factory.Get(),b,packed,m,false);
        }
        exercise(factory.Get(),b,packed,{1920,1080,60},true);
    }
    {
        Reader r;r.open(factory.Get(),id,false,{640,480,20});
        r.check(true,false);
    }
    puts("Media Foundation reader, color, interval, scope, lock, restart, no input and black samples passed");
}
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    if(argc!=2 || FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    if(FAILED(MFStartup(MF_VERSION)))return 3;
    auto dll=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if(!dll)return 4;
    int rc=0;
    try{test(dll);}
    catch(const std::exception& e){fprintf(stderr,"Failed %s\n",e.what());rc=1;}
    MFShutdown();CoUninitialize();
    using Can=HRESULT(WINAPI*)();
    auto can=reinterpret_cast<Can>(GetProcAddress(dll,"DllCanUnloadNow"));
    if(!can||can()!=S_OK){fprintf(stderr,"Objects not released\n");return 5;}
    FreeLibrary(dll);return rc;
}
