#pragma once
#include <windows.h>
#include "pcm.h"
#include <string>

namespace veilmic {
#ifdef VEILLINK_TEST_BUS
inline const std::wstring test=L"Local\\VeilLink.Microphone.Test."+std::to_wstring(GetCurrentProcessId());
inline const wchar_t* const name=test.c_str();
#else
constexpr wchar_t name[]=L"Local\\VeilLink.Microphone.1.6E0FA98A";
#endif
constexpr wchar_t directId[]=L"veillink:microphone";
constexpr wchar_t systemId[]=L"veillink:system-microphone";
constexpr GUID filterId={0x06da2679,0xabb1,0x4d11,{0xb6,0xa6,0x63,0x68,0x44,0x64,0xfe,0x30}};
struct alignas(8) AudioBus {
    volatile LONG seq;
    DWORD epoch;
    ULONGLONG stamp;
    Buffer buffer;
};
static_assert(offsetof(AudioBus,buffer)==16);
class Map {
    HANDLE handle=nullptr;
protected:
    AudioBus* bus=nullptr;
    bool open(bool writer) noexcept {
        if(bus)return true;
        handle=writer?CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(AudioBus),name):
            OpenFileMappingW(FILE_MAP_READ,FALSE,name);
        if(!handle)return false;
        bus=static_cast<AudioBus*>(MapViewOfFile(handle,writer?FILE_MAP_WRITE:FILE_MAP_READ,0,0,sizeof(AudioBus)));
        if(!bus){CloseHandle(handle);handle=nullptr;}
        return bus!=nullptr;
    }
    void close(){
        if(bus)UnmapViewOfFile(bus);
        if(handle)CloseHandle(handle);
        bus=nullptr;handle=nullptr;
    }
public:
    Map()=default;
    Map(const Map&)=delete;
    ~Map(){close();}
};
class Writer:private Map {
public:
    bool start(){
        if(!open(true))return false;
        InterlockedExchange(&bus->seq,1);
        ++bus->epoch;bus->stamp=0;
        SecureZeroMemory(&bus->buffer,sizeof(Buffer));
        InterlockedIncrement(&bus->seq);
        return true;
    }
    void stop(){
        if(!bus)return;
        InterlockedIncrement(&bus->seq);
        ++bus->epoch;bus->stamp=0;
        SecureZeroMemory(&bus->buffer,sizeof(Buffer));
        InterlockedIncrement(&bus->seq);
        close();
    }
    void write(const Frame* src,unsigned n,ULONGLONG now=GetTickCount64()){
        if(!bus)return;
        InterlockedIncrement(&bus->seq);
        if(now-bus->stamp>expiryMs){
            ++bus->epoch;
            SecureZeroMemory(&bus->buffer,sizeof(Buffer));
        }
        bus->buffer.push(src,n);
        bus->stamp=now;
        InterlockedIncrement(&bus->seq);
    }
};
class Reader:private Map {
    ULONGLONG cursor=0;
    DWORD epoch=0;
public:
    void read(Frame* out){
        if(open(false))for(int i=0;i<3;i++){
            LONG seq=bus->seq;MemoryBarrier();
            if(seq&1)continue;
            DWORD current=bus->epoch;
            auto now=GetTickCount64();
            if(!bus->stamp || now-bus->stamp>expiryMs)break;
            auto pos=epoch==current?cursor:~0ull;
            bus->buffer.read(pos,out,quantum);
            MemoryBarrier();
            if(seq==bus->seq){cursor=pos;epoch=current;return;}
        }
        SecureZeroMemory(out,quantum*sizeof(Frame));
    }
};
}
