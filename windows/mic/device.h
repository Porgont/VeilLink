#pragma once
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include <ks.h>
#include "pcm.h"
#include "protocol.h"

namespace veilmic {
// Only target the project's root-enumerated WaveRT interface. Never send
// audio to a default device, or to a device selected by friendly name.
class Device {
    HANDLE file=INVALID_HANDLE_VALUE;
    struct Message {
        KSPROPERTY property;
        Frame data[maxFrames];
    };
    static_assert(offsetof(Message,data)==sizeof(KSPROPERTY));
    bool transmit(ULONG id,const Frame* data,unsigned n){
        if(file==INVALID_HANDLE_VALUE || n>maxFrames)return false;
        Message m;
        m.property={control,id,KSPROPERTY_TYPE_SET};
        if(n)memcpy(m.data,data,n*sizeof(Frame));
        DWORD value=0,returned=0;
        BOOL ok=DeviceIoControl(file,IOCTL_KS_PROPERTY,&m,DWORD(sizeof(KSPROPERTY)+n*sizeof(Frame)),
            &value,sizeof(value),&returned,nullptr);
        SecureZeroMemory(&m,sizeof(m));
        return ok!=FALSE;
    }
public:
    Device()=default;
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    ~Device(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
    bool find(bool connect){
        if(file!=INVALID_HANDLE_VALUE)return true;
        constexpr GUID audio={0x6994ad04,0x93ef,0x11d0,{0xa3,0xcc,0,0xa0,0xc9,0x22,0x31,0x96}};
        HDEVINFO set=SetupDiGetClassDevsW(&audio,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT);
        if(set==INVALID_HANDLE_VALUE)return false;
        SP_DEVICE_INTERFACE_DATA info{};info.cbSize=sizeof(info);
        bool found=false;
        for(DWORD i=0;SetupDiEnumDeviceInterfaces(set,nullptr,&audio,i,&info);++i){
            alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) BYTE buf[4096]{};
            auto detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf);
            detail->cbSize=sizeof(*detail);
            SP_DEVINFO_DATA dev{};dev.cbSize=sizeof(dev);
            if(!SetupDiGetDeviceInterfaceDetailW(set,&info,detail,sizeof(buf),nullptr,&dev))continue;
            auto suffix=wcsrchr(detail->DevicePath,L'\\');
            if(!suffix || _wcsicmp(suffix,L"\\Wave"))continue;
            WCHAR id[256]{};DWORD type=0;
            if(!SetupDiGetDeviceRegistryPropertyW(set,&dev,SPDRP_HARDWAREID,&type,
                reinterpret_cast<BYTE*>(id),sizeof(id)-sizeof(WCHAR),nullptr) ||
                type!=REG_MULTI_SZ || _wcsicmp(id,L"Root\\VeilLinkMic"))continue;
            if(!connect){found=true;break;}
            file=CreateFileW(detail->DevicePath,GENERIC_READ|GENERIC_WRITE,
                FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
            if(file!=INVALID_HANDLE_VALUE){
                found=transmit(reset,nullptr,0);
                if(!found){CloseHandle(file);file=INVALID_HANDLE_VALUE;}
                break;
            }
        }
        SetupDiDestroyDeviceInfoList(set);
        return found;
    }
    bool write(const Frame* data,unsigned n){return transmit(send,data,n);}
    void close(){
        if(file!=INVALID_HANDLE_VALUE){
            transmit(reset,nullptr,0);
            CloseHandle(file);file=INVALID_HANDLE_VALUE;
        }
    }
};
}
