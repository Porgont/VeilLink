#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <string>
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include "../mic/bus.h"
#include "../mic/resample.h"
#include "../mic/usb.h"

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
veilmic::UsbMicrophone endpoint;
bool useEndpoint=false;
veilmic::Writer mic;
veilmic::Converter converter;
int micRate=0;
}

#ifdef VEILLINK_TEST_BUS
API unsigned vl_test_mic(){
    static veilmic::Reader reader;
    veilmic::Frame data[veilmic::quantum];
    reader.read(data);
    return unsigned(USHORT(data[0].left)) | (unsigned(USHORT(data[0].right))<<16);
}
#endif
API HRESULT vl_cables(wchar_t* names,int size) {
    if(!names || size<2) return E_INVALIDARG;
    names[0]=0;
    ComPtr<IMMDeviceEnumerator> en;
    TRY(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&en)));
    ComPtr<IMMDeviceCollection> list;
    TRY(en->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&list));
    UINT count=0; TRY(list->GetCount(&count));
    std::wstring out;
#ifndef VEILLINK_TEST_BUS
    if(veilmic::UsbMicrophone::available())out=std::wstring(veilmic::systemId)+L"\tVeilLink Microphone · Windows\n";
#endif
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

API HRESULT vl_system_mic_start(){
#ifdef VEILLINK_TEST_BUS
    return E_NOTIMPL;
#else
    return endpoint.open();
#endif
}
API void vl_system_mic_stop(){
    endpoint.close();
}
API void vl_audio_close() {
    if(useEndpoint)endpoint.silence();
    useEndpoint=false;
    mic.stop();converter={};micRate=0;
    if(client) { client->Stop(); client->Reset(); }
    renderer.Reset(); client.Reset(); capacity=0; started=false;
}
API HRESULT vl_audio_open(const wchar_t* id,int rate) {
    vl_audio_close();
    if(!id || !*id || (rate!=48000 && rate!=44100)) return E_INVALIDARG;
#ifndef VEILLINK_TEST_BUS
    if(!_wcsicmp(id,veilmic::systemId)){
        if(!endpoint.ready())return HRESULT_FROM_WIN32(ERROR_NOT_READY);
        useEndpoint=true;micRate=rate;return S_OK;
    }
#endif
    if(!_wcsicmp(id,veilmic::directId)){
        if(!mic.start())return E_FAIL;
        micRate=rate;
        return S_OK;
    }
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
    if(micRate){
        if(!pcm || samples<=0 || samples%2 || samples>micRate/5)return E_INVALIDARG;
        veilmic::Frame data[4800];
        unsigned n=converter.convert(pcm,samples/2,micRate,data);
        if(n && useEndpoint){if(!endpoint.push(data,n))n=0;}
        else if(n)mic.write(data,n);
        SecureZeroMemory(data,sizeof(data));
        return n?S_OK:E_INVALIDARG;
    }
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
