#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <string>
#include <algorithm>
#include <cstdint>
#include <cwctype>

using Microsoft::WRL::ComPtr;
#define API extern "C" __declspec(dllexport)
#define TRY(op) do { HRESULT hr0=(op); if(FAILED(hr0)) return hr0; } while(0)
namespace {
std::wstring property(IMMDevice* d, const PROPERTYKEY& key) {
    ComPtr<IPropertyStore> props;
    if(FAILED(d->OpenPropertyStore(STGM_READ,&props))) return {};
    PROPVARIANT v; PropVariantInit(&v);
    std::wstring result;
    if(SUCCEEDED(props->GetValue(key,&v)) && v.vt==VT_LPWSTR && v.pwszVal)
        result=v.pwszVal;
    PropVariantClear(&v);
    return result;
}
// Never use the Windows default output. Speakers, headphones, Remote Desktop,
// monitoring mixers and unrelated virtual endpoints are deliberately excluded.
bool cable(IMMDevice* d) {
    std::wstring label=property(d,PKEY_DeviceInterface_FriendlyName);
    if(label.empty()) label=property(d,PKEY_Device_FriendlyName);
    std::transform(label.begin(),label.end(),label.begin(),[](wchar_t c){return (wchar_t)towupper(c);});
    return label.find(L"VB-AUDIO")!=label.npos && label.find(L"CABLE")!=label.npos;
}
ComPtr<IAudioClient> client;
ComPtr<IAudioRenderClient> renderer;
UINT32 capacity=0, warmup=0;
bool started=false;
}

API HRESULT vl_cables(wchar_t* names,int size) {
    if(!names || size<2) return E_INVALIDARG;
    names[0]=0;
    ComPtr<IMMDeviceEnumerator> en;
    TRY(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&en)));
    ComPtr<IMMDeviceCollection> list;
    TRY(en->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&list));
    UINT count=0; TRY(list->GetCount(&count));
    std::wstring out;
    for(UINT i=0;i<count;i++) {
        ComPtr<IMMDevice> dev;
        if(FAILED(list->Item(i,&dev)) || !cable(dev.Get())) continue;
        LPWSTR id=nullptr;
        if(FAILED(dev->GetId(&id))) continue;
        auto label=property(dev.Get(),PKEY_Device_FriendlyName);
        for(auto& c:label) if(c<' ') c=' ';
        out+=std::wstring(id)+L"\t"+label+L"\n";
        CoTaskMemFree(id);
    }
    if(out.size()>=(size_t)size) return E_OUTOFMEMORY;
    wcscpy_s(names,size,out.c_str());
    return S_OK;
}

API void vl_audio_close() {
    if(client) { client->Stop(); client->Reset(); }
    renderer.Reset(); client.Reset(); capacity=0; started=false;
}
API HRESULT vl_audio_open(const wchar_t* id,int rate) {
    vl_audio_close();
    if(!id || !*id || (rate!=48000 && rate!=44100)) return E_INVALIDARG;
    ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; ComPtr<IMMEndpoint> end;
    TRY(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&en)));
    TRY(en->GetDevice(id,&d));
    TRY(d.As(&end));
    EDataFlow flow=eAll;
    TRY(end->GetDataFlow(&flow));
    if(flow!=eRender || !cable(d.Get())) return E_ACCESSDENIED;
    TRY(d->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,(void**)client.GetAddressOf()));
    WAVEFORMATEX fmt{};
    fmt.wFormatTag=WAVE_FORMAT_PCM;
    fmt.nSamplesPerSec=rate; fmt.nChannels=2; fmt.wBitsPerSample=16;
    fmt.nBlockAlign=4; fmt.nAvgBytesPerSec=4*rate;
    TRY(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|
        AUDCLNT_STREAMFLAGS_NOPERSIST,800000,0,&fmt,nullptr));
    TRY(client->GetBufferSize(&capacity));
    warmup=std::min(capacity/2,UINT32(rate/50));
    TRY(client->GetService(IID_PPV_ARGS(&renderer)));
    return S_OK;
}
// Input has already been validated, metered and converted to stereo. Skip a
// packet in preference to unbounded latency when a virtual device stalls.
API HRESULT vl_audio_write(const int16_t* pcm,int samples) {
    if(!renderer || !client || !pcm || samples<=0 || samples%2) return E_INVALIDARG;
    UINT32 padding=0; TRY(client->GetCurrentPadding(&padding));
    const UINT32 frames=samples/2;
    if(padding+frames>capacity) return S_FALSE;
    BYTE* p=nullptr; TRY(renderer->GetBuffer(frames,&p));
    memcpy(p,pcm,frames*4);
    TRY(renderer->ReleaseBuffer(frames,0));
    if(!started && padding+frames>=warmup) {
        TRY(client->Start());
        started=true;
    }
    return S_OK;
}
