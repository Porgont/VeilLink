// Exercise the actual, unregistered DLL. No graph is started and no pixels are read.
#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>
#include <cstdio>
#include <memory>
#include <vector>
#include <stdexcept>
using Microsoft::WRL::ComPtr;

namespace {
const CLSID cameraId={0xb354ceb9,0xe8a3,0x4266,{0xac,0xfd,0x5a,0x57,0x2f,0xbc,0x7f,0x64}};
#define EXPECT(cond) do {if(!(cond)) throw std::runtime_error(#cond);} while(0)

struct Media {
    AM_MEDIA_TYPE *ptr{};
    Media()=default;
    Media(const Media&)=delete;
    ~Media(){
        if(!ptr)return;
        CoTaskMemFree(ptr->pbFormat);
        if(ptr->pUnk)ptr->pUnk->Release();
        CoTaskMemFree(ptr);
    }
    VIDEOINFOHEADER& video() const{
        EXPECT(ptr && ptr->formattype==FORMAT_VideoInfo && ptr->cbFormat>=sizeof(VIDEOINFOHEADER));
        return *reinterpret_cast<VIDEOINFOHEADER*>(ptr->pbFormat);
    }
};

struct Mode {int w,h,hz;};
void test(HMODULE dll){
    using Entry=HRESULT (WINAPI *)(REFCLSID,REFIID,LPVOID*);
    const auto entry=reinterpret_cast<Entry>(GetProcAddress(dll,"DllGetClassObject"));
    EXPECT(entry);
    ComPtr<IClassFactory> factory;
    EXPECT(entry(cameraId,IID_PPV_ARGS(&factory))==S_OK);
    ComPtr<IBaseFilter> filter;
    EXPECT(factory->CreateInstance(nullptr,IID_PPV_ARGS(&filter))==S_OK);
    ComPtr<IPin> pin;
    EXPECT(filter->FindPin(L"Capture",&pin)==S_OK);
    ComPtr<IAMStreamConfig> config;
    EXPECT(pin.As(&config)==S_OK);
    int count=0,bytes=0;
    EXPECT(config->GetNumberOfCapabilities(&count,&bytes)==S_OK);
    EXPECT(count>0 && bytes==sizeof(VIDEO_STREAM_CONFIG_CAPS));

    const Mode requested[]={{800,600,30},{640,480,20},{320,240,15},{176,144,5},{1280,720,30},{1920,1080,60}};
    for(const auto& item:requested){
        bool advertised=false;
        for(int i=0;i<count;++i){
            VIDEO_STREAM_CONFIG_CAPS caps{};
            Media offer;
            EXPECT(config->GetStreamCaps(i,&offer.ptr,reinterpret_cast<BYTE*>(&caps))==S_OK);
            auto& b=offer.video().bmiHeader;
            if(offer.ptr->subtype==MEDIASUBTYPE_YUY2 && b.biWidth==item.w && b.biHeight==item.h){
                advertised=caps.MinFrameInterval<=10000000/item.hz && caps.MaxFrameInterval>=10000000/item.hz;
                break;
            }
        }
        EXPECT(advertised);
        // Reproduce Unity's request. Only width, height, subtype and interval change.
        Media request;
        EXPECT(config->GetFormat(&request.ptr)==S_OK);
        auto& vi=request.video();
        auto& b=vi.bmiHeader;
        request.ptr->subtype=MEDIASUBTYPE_YUY2;
        vi.AvgTimePerFrame=10000000/item.hz;
        b.biWidth=item.w;b.biHeight=item.h;
        b.biCompression=BI_RGB;b.biBitCount=24;
        b.biSizeImage=720*1280*3;
        request.ptr->lSampleSize=b.biSizeImage;
        EXPECT(pin->QueryAccept(request.ptr)==S_FALSE);
        EXPECT(config->SetFormat(request.ptr)==S_OK);
        EXPECT(b.biBitCount==24 && b.biCompression==BI_RGB);
        Media negotiated;
        EXPECT(config->GetFormat(&negotiated.ptr)==S_OK);
        EXPECT(pin->QueryAccept(negotiated.ptr)==S_OK);
        auto& info=negotiated.video();
        auto& image=info.bmiHeader;
        EXPECT(negotiated.ptr->subtype==MEDIASUBTYPE_YUY2 && info.AvgTimePerFrame==vi.AvgTimePerFrame);
        EXPECT(image.biWidth==item.w && image.biHeight==item.h);
        EXPECT(image.biBitCount==16 && image.biCompression==MEDIASUBTYPE_YUY2.Data1);
        EXPECT(image.biSizeImage==DWORD(item.w*item.h*2) && negotiated.ptr->lSampleSize==image.biSizeImage);
        ComPtr<IEnumMediaTypes> e;
        EXPECT(pin->EnumMediaTypes(&e)==S_OK);
        Media first;
        EXPECT(e->Next(1,&first.ptr,nullptr)==S_OK);
        EXPECT(first.ptr->subtype==MEDIASUBTYPE_YUY2 && first.ptr->lSampleSize==image.biSizeImage);
        EXPECT(pin->QueryAccept(first.ptr)==S_OK);
        negotiated.ptr->lSampleSize=1;
        EXPECT(pin->QueryAccept(negotiated.ptr)==S_FALSE);
        vi.AvgTimePerFrame=1;
        EXPECT(FAILED(config->SetFormat(request.ptr)));
        vi.AvgTimePerFrame=333333;
        b.biWidth=32768;
        EXPECT(FAILED(config->SetFormat(request.ptr)));
        b.biWidth=item.w;
        request.ptr->subtype=MEDIASUBTYPE_MJPG;
        EXPECT(FAILED(config->SetFormat(request.ptr)));
        EXPECT(config->SetFormat(nullptr)==S_OK);
        std::printf("%dx%d at %d fps: canonical YUY2, validated pin size OK\n",item.w,item.h,item.hz);
    }
}
}

int wmain(int argc,wchar_t** argv){
    if(argc!=2 || FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    HMODULE dll=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll){CoUninitialize();return 3;}
    int code=0;
    try{test(dll);}
    catch(const std::exception& ex){std::fprintf(stderr,"Format test failed: %s\n",ex.what());code=1;}
    FreeLibrary(dll);
    CoUninitialize();
    return code;
}
