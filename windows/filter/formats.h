#pragma once
#include "bus.h"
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
struct Format {
    int w=1280,h=720;
    REFERENCE_TIME interval=333333;
    int layout=0; // 0 BGR24 (bottom up), 1 YUY2, 2 NV12
    GUID subtype() const {
        return layout==0?MEDIASUBTYPE_RGB24:(layout==1?MEDIASUBTYPE_YUY2:MEDIASUBTYPE_NV12);
    }
    DWORD size() const {
        return layout==0?((w*3+3)&~3)*h:(layout==1?w*h*2:w*h*3/2);
    }
    HRESULT make(AM_MEDIA_TYPE* mt) const {
        if(!mt) return E_POINTER;
        auto v=(VIDEOINFOHEADER*)CoTaskMemAlloc(sizeof(VIDEOINFOHEADER));
        if(!v) return E_OUTOFMEMORY;
        *v={}; *mt={};
        mt->majortype=MEDIATYPE_Video;
        mt->subtype=subtype();
        mt->formattype=FORMAT_VideoInfo;
        mt->pbFormat=(BYTE*)v;
        mt->cbFormat=sizeof(*v);
        mt->bFixedSizeSamples=TRUE;
        mt->lSampleSize=size();
        v->AvgTimePerFrame=interval;
        v->dwBitRate=(DWORD)std::min<LONGLONG>(UINT32_MAX,size()*80000000LL/interval);
        auto& b=v->bmiHeader;
        b.biSize=sizeof(b); b.biWidth=w; b.biHeight=h; b.biPlanes=1;
        b.biBitCount=layout==0?24:(layout==1?16:12);
        b.biCompression=layout==0?BI_RGB:mt->subtype.Data1;
        b.biSizeImage=size();
        return S_OK;
    }
    HRESULT allocate(AM_MEDIA_TYPE** p) const {
        if(!p) return E_POINTER;
        *p=(AM_MEDIA_TYPE*)CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE));
        if(!*p) return E_OUTOFMEMORY;
        auto hr=make(*p);
        if(FAILED(hr)) { CoTaskMemFree(*p); *p=nullptr; }
        return hr;
    }
    enum class Context { Connection, Configuration };
    bool parse(const AM_MEDIA_TYPE* mt, Context context=Context::Connection) {
        if(!mt || mt->majortype!=MEDIATYPE_Video || !mt->pbFormat ||
            mt->formattype!=FORMAT_VideoInfo || mt->cbFormat<sizeof(VIDEOINFOHEADER)) return false;
        const auto& v=*(const VIDEOINFOHEADER*)mt->pbFormat;
        auto& b=v.bmiHeader;
        if(!dimensions(b.biWidth,b.biHeight) || b.biPlanes!=1 || b.biSize<sizeof(BITMAPINFOHEADER))return false;
        if(mt->subtype==MEDIASUBTYPE_RGB24) layout=0;
        else if(mt->subtype==MEDIASUBTYPE_YUY2) layout=1;
        else if(mt->subtype==MEDIASUBTYPE_NV12) layout=2;
        else return false;
        w=b.biWidth; h=b.biHeight;
        interval=v.AvgTimePerFrame?v.AvgTimePerFrame:333333;
        if(interval<20833 || interval>10000000)return false;
        // Unity changes the subtype, dimensions and frame interval of GetFormat()
        // but leaves the old RGB bit depth, compression and sizes in SetFormat().
        // This step selects a mode only. make() regenerates ALL derived fields.
        // Never accept stale buffer metadata during the actual pin connection.
        if(context==Context::Configuration)return true;
        return b.biBitCount==(layout==0?24:layout==1?16:12) &&
               b.biCompression==(layout==0?BI_RGB:mt->subtype.Data1) &&
               (!b.biSizeImage || b.biSizeImage>=size()) &&
               (!mt->lSampleSize || mt->lSampleSize>=size());
    }
};
inline std::vector<Format> available(Format first) {
    std::vector<Format> formats{first};
    const int modes[][2]={{1280,720},{640,480},{1920,1080},{720,1280},{1080,1920},{640,360},
        {960,540},{854,480},{1280,960},{2560,1440},{3840,2160},{800,600},{320,240},{176,144},{480,640}};
    for(auto& res:modes) for(int layout:{0,1,2}) {
        if(res[0]!=first.w || res[1]!=first.h || layout!=first.layout)
            formats.push_back({res[0],res[1],333333,layout});
    }
    return formats;
}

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
    void black(BYTE* dest,const Format& f) {
        auto n=f.w*f.h;
        if(!f.layout) memset(dest,0,f.size());
        else if(f.layout==1) std::fill_n((uint16_t*)dest,n,(uint16_t)0x8010);
        else {memset(dest,16,n); memset(dest+n,128,n/2);}
    }
    bool snapshot(int& w,int& h,LONG& seq) {
        if(!map.bus && GetTickCount64()>=nextTry) {
            map.open(false); nextTry=GetTickCount64()+250;
        }
        if(!map.bus) return false;
        auto& b=*map.bus;
        for(int attempt=0;attempt<4;++attempt) {
            seq=b.seq; MemoryBarrier();
            if(seq&1) { Sleep(1); continue; }
            w=b.w; h=b.h;
            if(!allowed(b) || b.tag!=version || !b.enabled || GetTickCount()-b.tick>expiryMs || !dimensions(w,h))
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
    Format preferred() {
        if(map.open(false)) {
            auto& b=*map.bus;
            if(b.tag==version && b.enabled && dimensions(b.w,b.h) && GetTickCount()-b.tick<=expiryMs) {
                return {(int)b.w,(int)b.h,10000000/std::clamp(b.fps,1u,480u),0};
            }
        }
        return {};
    }
    void draw(BYTE* dest,const Format& f) {
        int sw=0,sh=0; LONG seq=0;
        if(!snapshot(sw,sh,seq)) { black(dest,f); return; }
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
                libyuv::kFilterBilinear)) { black(dest,f); return; }
            y=fit.data();
        }
        int rc;
        auto* u=y+n; auto* v=u+n/4;
        if(!f.layout) {
            const int pitch=(f.w*3+3)&~3;
            if(pitch!=f.w*3) memset(dest,0,f.size());
            rc=libyuv::I420ToRGB24(y,f.w,u,f.w/2,v,f.w/2,dest,pitch,f.w,-f.h);
        } else if(f.layout==1)
            rc=libyuv::I420ToYUY2(y,f.w,u,f.w/2,v,f.w/2,dest,f.w*2,f.w,f.h);
        else
            rc=libyuv::I420ToNV12(y,f.w,u,f.w/2,v,f.w/2,dest,f.w,dest+n,f.w,f.w,f.h);
        MemoryBarrier();
        if(rc || !allowed(*map.bus) || !map.bus->enabled || GetTickCount()-map.bus->tick>expiryMs) black(dest,f);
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
