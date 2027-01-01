// Run on a Windows 11 test machine with the VeilLink driver already installed.
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdio>
#include "../windows/mic/pcm.h"

extern "C" HRESULT vl_audio_open(const wchar_t*,int);
extern "C" HRESULT vl_audio_write(const short*,int);
extern "C" void vl_audio_close();
extern "C" HRESULT vl_system_mic_start();
extern "C" void vl_system_mic_stop();

using Microsoft::WRL::ComPtr;
namespace {
HRESULT findEndpoint(IMMDeviceEnumerator* enumerator, IMMDevice** result) {
    ComPtr<IMMDeviceCollection> devices;
    auto status=enumerator->EnumAudioEndpoints(eCapture,DEVICE_STATE_ACTIVE,&devices);
    if(FAILED(status))return status;
    UINT count=0;
    if(FAILED(status=devices->GetCount(&count)))return status;
    for(UINT i=0;i<count;i++) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> properties;
        if(FAILED(devices->Item(i,&device)) || FAILED(device->OpenPropertyStore(STGM_READ,&properties)))continue;
        PROPVARIANT name{};
        if(FAILED(properties->GetValue(PKEY_DeviceInterface_FriendlyName,&name)))continue;
        bool match=name.vt==VT_LPWSTR && name.pwszVal &&
            (!_wcsicmp(name.pwszVal,L"VeilLink") || !_wcsicmp(name.pwszVal,L"VeilLink Microphone"));
        PropVariantClear(&name);
        if(match)return device.CopyTo(result);
    }
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

#define CHECK(test) do { auto hr=(test); if(FAILED(hr)){std::printf("%s: %08lx\n",#test,ULONG(hr));return 1;} } while(false)

int record() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> audio;
    ComPtr<IAudioCaptureClient> capture;
    CHECK(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&enumerator)));
    CHECK(vl_system_mic_start());
    struct EndpointGuard{~EndpointGuard(){vl_system_mic_stop();}} endpointGuard;
    auto deadline=GetTickCount64()+15000;
    while(FAILED(findEndpoint(enumerator.Get(),&device)) && GetTickCount64()<deadline)Sleep(100);
    if(!device){
        std::puts("Windows did not enumerate the VeilLink capture endpoint.");
        return 1;
    }
    ComPtr<IPropertyStore> props;
    CHECK(device->OpenPropertyStore(STGM_READ,&props));
    PROPVARIANT friendly{};
    CHECK(props->GetValue(PKEY_Device_FriendlyName,&friendly));
    if(friendly.vt==VT_LPWSTR && friendly.pwszVal){
        char name[512]{};
        if(WideCharToMultiByte(CP_UTF8,0,friendly.pwszVal,-1,name,sizeof(name),nullptr,nullptr))
            std::printf("Windows capture endpoint: %s\n",name);
    }
    PropVariantClear(&friendly);
    CHECK(device->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
        reinterpret_cast<void**>(audio.GetAddressOf())));

    // Use shared-mode conversion so the test can inspect stereo PCM even if
    // the user has selected a different input format in the control panel.
    WAVEFORMATEX format={WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
    constexpr DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|
        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|AUDCLNT_STREAMFLAGS_NOPERSIST;
    CHECK(audio->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,0,0,&format,nullptr));

    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!event)return 1;
    struct EventGuard{ HANDLE event;~EventGuard(){CloseHandle(event);} } eventGuard{event};
    CHECK(audio->SetEventHandle(event));
    CHECK(audio->GetService(IID_PPV_ARGS(&capture)));

    CHECK(vl_audio_open(L"veillink:system-microphone",veilmic::rate));
    struct WriterGuard{~WriterGuard(){vl_audio_close();}} writerGuard;

    std::array<veilmic::Frame,veilmic::quantum> data{};
    for(size_t i=0;i<data.size();i++){
        auto left=short(4000*std::sin(i*6.283185307179586/48));
        auto right=short(8000*std::sin(i*6.283185307179586/24));
        data[i]={left,right};
    }

    CHECK(audio->Start());
    auto start=GetTickCount64();
    ULONGLONG nextSend=start;
    bool stoppedFeeding=false;
    unsigned leftPeak=0,rightPeak=0,quietFrames=0,lateFrames=0,events=0;
    while(GetTickCount64()-start<1250){
        auto now=GetTickCount64();
        if(now-start<750 && now>=nextSend){
            CHECK(vl_audio_write(reinterpret_cast<const short*>(data.data()),int(data.size()*2)));
            nextSend=now+10;
        }else if(now-start>=750 && !stoppedFeeding){
            vl_audio_close();
            stoppedFeeding=true;
        }
        if(WaitForSingleObject(event,5)==WAIT_OBJECT_0)++events;
        UINT32 size=0;
        CHECK(capture->GetNextPacketSize(&size));
        while(size){
            BYTE* bytes;
            DWORD packetFlags;
            CHECK(capture->GetBuffer(&bytes,&size,&packetFlags,nullptr,nullptr));
            for(UINT32 i=0;i<size;i++){
                auto frame=(packetFlags&AUDCLNT_BUFFERFLAGS_SILENT) ?
                    veilmic::Frame{} : reinterpret_cast<const veilmic::Frame*>(bytes)[i];
                auto left=unsigned(std::abs(int(frame.left))),right=unsigned(std::abs(int(frame.right)));
                if(now-start<750){
                    if(left>leftPeak)leftPeak=left;
                    if(right>rightPeak)rightPeak=right;
                }
                if(now-start>1050){
                    ++lateFrames;
                    if(left<=1 && right<=1)++quietFrames;
                }
            }
            CHECK(capture->ReleaseBuffer(size));
            CHECK(capture->GetNextPacketSize(&size));
        }
    }
    CHECK(audio->Stop());
    std::printf("Capture events %u, left peak %u, right peak %u, silent frames %u/%u\n",
        events,leftPeak,rightPeak,quietFrames,lateFrames);
    return events>10 && leftPeak>100 && rightPeak>leftPeak*3/2 && lateFrames>2400 && quietFrames==lateFrames ? 0 : 1;
}
}

int main() {
    CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    auto status=record();
    CoUninitialize();
    return status;
}
