#pragma once
#include <windows.h>
#include <dshow.h>
#include <atomic>
#include <algorithm>
#include <vector>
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
template<class Format>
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
