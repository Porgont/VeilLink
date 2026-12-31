#include "source.h"

namespace veil::systemcam {
// Frame Server supplies the publisher's per-session ID and rate through
// IMFActivate. Delegate the attribute bag to Media Foundation.
class Activate final: public IMFActivate, Counted {
    ComPtr<IMFAttributes> bag;
public:
    HRESULT init(){return MFCreateAttributes(&bag,8);}
    VL_REFS
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        VL_OUTPUT(out);
        if(id!=IID_IUnknown && id!=__uuidof(IMFActivate) && id!=__uuidof(IMFAttributes))return E_NOINTERFACE;
        *out=static_cast<IMFActivate*>(this);AddRef();return S_OK;
    }
    STDMETHODIMP ActivateObject(REFIID id,void** out) override {return Source::create(bag.Get(),id,out);}
    STDMETHODIMP ShutdownObject() override {return E_NOTIMPL;}
    STDMETHODIMP DetachObject() override {return E_NOTIMPL;}

#define FORWARD(method,signature,args) STDMETHODIMP method signature override {return bag->method args;}
    FORWARD(GetItem,(REFGUID k,PROPVARIANT* v),(k,v))
    FORWARD(GetItemType,(REFGUID k,MF_ATTRIBUTE_TYPE* v),(k,v))
    FORWARD(CompareItem,(REFGUID k,REFPROPVARIANT v,BOOL* b),(k,v,b))
    FORWARD(Compare,(IMFAttributes* a,MF_ATTRIBUTES_MATCH_TYPE t,BOOL* b),(a,t,b))
    FORWARD(GetUINT32,(REFGUID k,UINT32* v),(k,v))
    FORWARD(GetUINT64,(REFGUID k,UINT64* v),(k,v))
    FORWARD(GetDouble,(REFGUID k,double* v),(k,v))
    FORWARD(GetGUID,(REFGUID k,GUID* v),(k,v))
    FORWARD(GetStringLength,(REFGUID k,UINT32* n),(k,n))
    FORWARD(GetString,(REFGUID k,LPWSTR s,UINT32 n,UINT32* used),(k,s,n,used))
    FORWARD(GetAllocatedString,(REFGUID k,LPWSTR* s,UINT32* n),(k,s,n))
    FORWARD(GetBlobSize,(REFGUID k,UINT32* n),(k,n))
    FORWARD(GetBlob,(REFGUID k,UINT8* s,UINT32 n,UINT32* used),(k,s,n,used))
    FORWARD(GetAllocatedBlob,(REFGUID k,UINT8** s,UINT32* n),(k,s,n))
    FORWARD(GetUnknown,(REFGUID k,REFIID id,void** p),(k,id,p))
    FORWARD(SetItem,(REFGUID k,REFPROPVARIANT v),(k,v))
    FORWARD(DeleteItem,(REFGUID k),(k))
    FORWARD(DeleteAllItems,(),())
    FORWARD(SetUINT32,(REFGUID k,UINT32 v),(k,v))
    FORWARD(SetUINT64,(REFGUID k,UINT64 v),(k,v))
    FORWARD(SetDouble,(REFGUID k,double v),(k,v))
    FORWARD(SetGUID,(REFGUID k,REFGUID v),(k,v))
    FORWARD(SetString,(REFGUID k,LPCWSTR v),(k,v))
    FORWARD(SetBlob,(REFGUID k,const UINT8* s,UINT32 n),(k,s,n))
    FORWARD(SetUnknown,(REFGUID k,IUnknown* v),(k,v))
    FORWARD(LockStore,(),())
    FORWARD(UnlockStore,(),())
    FORWARD(GetCount,(UINT32* n),(n))
    FORWARD(GetItemByIndex,(UINT32 i,GUID* k,PROPVARIANT* v),(i,k,v))
    FORWARD(CopyAllItems,(IMFAttributes* to),(to))
#undef FORWARD
};

class Factory final: public IClassFactory, Counted {
public:
    VL_REFS
    STDMETHODIMP QueryInterface(REFIID id,void** out) override {
        VL_OUTPUT(out);
        if(id!=IID_IUnknown && id!=IID_IClassFactory)return E_NOINTERFACE;
        *out=static_cast<IClassFactory*>(this);AddRef();return S_OK;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer,REFIID id,void** out) override {
        VL_OUTPUT(out);
        if(outer)return CLASS_E_NOAGGREGATION;
        if(id==__uuidof(IMFMediaSource)||id==__uuidof(IMFMediaSourceEx))
            return Source::create(nullptr,id,out);
        ComPtr<Activate> a;a.Attach(new(std::nothrow) Activate);
        if(!a)return E_OUTOFMEMORY;
        VL_TRY(a->init());
        return a->QueryInterface(id,out);
    }
    STDMETHODIMP LockServer(BOOL on) override {living+=on?1:-1;return S_OK;}
};
}

STDAPI DllCanUnloadNow(){return veil::systemcam::living==0?S_OK:S_FALSE;}
STDAPI DllGetClassObject(REFCLSID cls,REFIID id,void** out){
    VL_OUTPUT(out);
    if(cls!=veil::systemcam::sourceId)return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory=new(std::nothrow) veil::systemcam::Factory;
    if(!factory)return E_OUTOFMEMORY;
    auto hr=factory->QueryInterface(id,out);
    factory->Release();return hr;
}
