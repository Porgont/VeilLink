#pragma once
#include "pixels.h"
#include "diagnostics.h"
#include <dshow.h>
#include <dvdmedia.h>
#include <libyuv.h>
#include <atomic>
#include <vector>
#include <cstdint>

namespace veil {
inline std::atomic<LONG> instances{0};
struct Tracked {
    Tracked(){ ++instances; }
    ~Tracked(){ --instances; }
};
inline void freeType(AM_MEDIA_TYPE& mt) {
    if(mt.pbFormat) CoTaskMemFree(mt.pbFormat);
    if(mt.pUnk) mt.pUnk->Release();
    mt={};
}
struct Type : public AM_MEDIA_TYPE {
    Type() : AM_MEDIA_TYPE{} {}
    Type(const Type&)=delete;
    ~Type(){freeType(*this);}
    HRESULT copy(const AM_MEDIA_TYPE& from) {
        if(!from.pbFormat || !from.cbFormat || from.cbFormat>4096) return E_INVALIDARG;
        BYTE* p=(BYTE*)CoTaskMemAlloc(from.cbFormat);
        if(!p) return E_OUTOFMEMORY;
        memcpy(p,from.pbFormat,from.cbFormat);
        freeType(*this);
        static_cast<AM_MEDIA_TYPE&>(*this)=from;
        pbFormat=p;
        if(pUnk) pUnk->AddRef();
        return S_OK;
    }
    void detach(AM_MEDIA_TYPE* dst) {
        *dst=*this;
        static_cast<AM_MEDIA_TYPE&>(*this)={};
    }
};
class FrameReader {
    Mapping map;
    wchar_t process[1024]{};
    bool allowed(const Bus& b) const {
        if(!b.allowed[0])return true;
        auto n=wcsnlen_s(b.allowed,1024);
        return n>0 && n<1024 && process[0] &&
          CompareStringOrdinal(b.allowed,(int)n,process,-1,TRUE)==CSTR_EQUAL;
    }
    std::vector<BYTE> copy, fit;
    ULONGLONG nextTry=0;
    bool snapshot(int& w,int& h,DWORD& tick,DWORD& epoch) {
        if(!map.bus && GetTickCount64()>=nextTry) {
            map.open(false); nextTry=GetTickCount64()+250;
        }
        if(!map.bus) return false;
        auto& b=*map.bus;
        for(int attempt=0;attempt<4;++attempt) {
            LONG seq=b.seq; MemoryBarrier();
            if(seq&1) { Sleep(1); continue; }
            w=b.w; h=b.h; tick=b.tick; epoch=b.privacyEpoch;
            if(!allowed(b) || b.tag!=version || !b.enabled || GetTickCount()-tick>expiryMs || !dimensions(w,h))
                return false;
            copy.resize(w*h*3/2);
            memcpy(copy.data(),b.planes,copy.size());
            MemoryBarrier();
            if(b.seq==seq) return true;
        }
        return false;
    }
public:
    FrameReader() {
        const DWORD size=GetModuleFileNameW(nullptr,process,1024);
        if(!size || size>=1024)process[0]=0;
    }
    bool selfie() const {
        const auto name=wcsrchr(process,L'\\');
        return _wcsicmp(name?name+1:process,L"VRChat.exe")==0;
    }
    Format preferred() {
        const bool vr=selfie();
        Format f=vr?selfieDefault():Format{};
        if(!map.open(false))return f;
        auto& b=*map.bus;
        for(int i=0;i<4;++i){
            LONG seq=b.seq;MemoryBarrier();
            if(seq&1){Sleep(1);continue;}
            uint32_t w=b.w,h=b.h,fps=b.fps,choice=b.preferred;
            bool current=b.enabled && GetTickCount()-b.tick<=expiryMs;
            MemoryBarrier();
            if(b.seq!=seq || b.tag!=version)continue;
            if(!vr && current && dimensions(w,h)){
                f.w=int(w);f.h=int(h);f.interval=10000000/std::clamp(fps,1u,480u);
            }
            if(choice && !vr)for(const auto& p:pixelTypes){
                if(p.id.Data1==choice && p.supports(f.w,f.h) && p.installed()){
                    f.pixel=&p;f.interval=std::max(f.interval,f.fastest());break;
                }
            }
            break;
        }
        return f;
    }
    DWORD draw(BYTE* dest,const Format& f,PixelWriter& writer,bool first=false) {
        int sw=0,sh=0; DWORD tick=0,epoch=0;
        if(!snapshot(sw,sh,tick,epoch)){
            if(first)CameraLog::emit("black",S_FALSE,&f,map.bus?(!allowed(*map.bus)?2:3):1);
            return writer.black(dest);
        }
        if(first)CameraLog::emit("source",S_OK,&f,MAKELONG(sw,sh));
        auto* y=copy.data();
        const int n=f.w*f.h, sn=sw*sh;
        if(sw!=f.w || sh!=f.h) {
            fit.resize(n*3/2);
            memset(fit.data(),16,n);
            memset(fit.data()+n,128,n/2);
            const double factor=std::min(double(f.w)/sw,double(f.h)/sh);
            int dw=std::max(2,(int)(sw*factor)&~1), dh=std::max(2,(int)(sh*factor)&~1);
            int left=(f.w-dw)/2&~1,top=(f.h-dh)/2&~1;
            int uv=top/2*(f.w/2)+left/2;
            if(libyuv::I420Scale(y,sw,y+sn,sw/2,y+sn+sn/4,sw/2,sw,sh,
                fit.data()+top*f.w+left,f.w,fit.data()+n+uv,f.w/2,fit.data()+n+n/4+uv,f.w/2,dw,dh,
                libyuv::kFilterBilinear)) return writer.black(dest);
            y=fit.data();
        }
        auto used=writer.write(dest,y);
        MemoryBarrier();
        if(!used || !allowed(*map.bus) || !map.bus->enabled || map.bus->tag!=version ||
           map.bus->privacyEpoch!=epoch || GetTickCount()-tick>expiryMs)return writer.black(dest);
        return used;
    }
};

class MediaEnum final : public IEnumMediaTypes, Tracked {
    ULONG cursor=0;
    std::atomic<ULONG> refs{1};
    std::vector<Format> formats;
public:
    MediaEnum(std::vector<Format> list, ULONG pos=0):cursor(pos),formats(std::move(list)) {}
    STDMETHODIMP QueryInterface(REFIID id,void** p) override {
        if(!p) return E_POINTER;
        *p=nullptr;
        if(id!=IID_IUnknown && id!=IID_IEnumMediaTypes) return E_NOINTERFACE;
        *p=(IEnumMediaTypes*)this; AddRef(); return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override {return ++refs;}
    STDMETHODIMP_(ULONG) Release() override {ULONG n=--refs; if(!n) delete this; return n;}
    STDMETHODIMP Next(ULONG count,AM_MEDIA_TYPE** list,ULONG* fetched) override {
        if(!list || (!fetched && count!=1)) return E_POINTER;
        ULONG n=0;
        while(n<count && cursor<formats.size()) {
            auto hr=formats[cursor].allocate(&list[n]);
            if(FAILED(hr)) return hr;
            ++n; ++cursor;
        }
        if(fetched) *fetched=n;
        return n==count?S_OK:S_FALSE;
    }
    STDMETHODIMP Skip(ULONG n) override {
        auto old=cursor; cursor+=(ULONG)std::min<size_t>(formats.size()-cursor,n);
        return cursor-old==n?S_OK:S_FALSE;
    }
    STDMETHODIMP Reset() override {cursor=0;return S_OK;}
    STDMETHODIMP Clone(IEnumMediaTypes** p) override {
        if(!p)return E_POINTER;
        *p=new(std::nothrow) MediaEnum(formats,cursor);
        return *p?S_OK:E_OUTOFMEMORY;
    }
};
}
