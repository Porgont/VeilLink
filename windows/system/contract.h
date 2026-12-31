#pragma once
#include <windows.h>
#include <objbase.h>
#include <stdint.h>
#include <cstring>
#include <string>
#include <vector>
#include "bus.h"

namespace veil::systemcam {
// A software camera for the Windows 11 Camera Frame Server. Only the small
// source DLL is installed. The camera and its channel live for one session.
inline constexpr CLSID sourceId={0x9c3c1c25,0x9733,0x4b48,{0xb5,0x12,0x9f,0xd5,0x22,0x79,0x91,0x59}};
inline constexpr GUID channelKey={0x73e5b189,0x66cc,0x483f,{0x93,0x91,0x3e,0x9d,0x43,0xab,0xd5,0x3e}};
inline constexpr GUID rateKey={0x7e808dcc,0xf550,0x4b10,{0x84,0x2e,0xae,0xd1,0x87,0x15,0x39,0x1d}};
inline constexpr GUID sizeKey={0x462d36a2,0x83b0,0x4d49,{0x8c,0x6a,0x8b,0x51,0x41,0xa9,0x39,0x58}};
inline constexpr DWORD request=0x564C4301;
inline constexpr DWORD maxDelay=250;

// Freeze dimensions and cadence for a single Windows device lifetime. Never
// allocate from an unvalidated activation attribute or a client-provided size.
struct VideoMode {
    UINT32 width=640,height=480,fps=20;
    bool valid() const noexcept {
        return dimensions(width,height) && fps>0 && fps<=(area()>2560*1440?60u:120u);
    }
    UINT32 area() const noexcept {return width*height;}
    UINT32 frameBytes() const noexcept {return area()*3/2;}
    UINT32 wireBytes() const noexcept {return frameBytes()+2*sizeof(DWORD);}
};

// Preserve the original 0.1.4 wire format at 640 x 480. Only the payload
// length varies. Each side computes it from the same negotiated mode.
class Packet {
    std::vector<BYTE> bytes;
    const UINT32 pixels;
public:
    explicit Packet(VideoMode mode):bytes(mode.wireBytes()),pixels(mode.area()){}
    Packet(const Packet&)=delete;
    Packet& operator=(const Packet&)=delete;
    ~Packet(){SecureZeroMemory(bytes.data(),bytes.size());}
    BYTE* wire() noexcept {return bytes.data();}
    DWORD length() const noexcept {return static_cast<DWORD>(bytes.size());}
    BYTE* data() noexcept {return wire()+2*sizeof(DWORD);}
    const BYTE* data() const noexcept {return bytes.data()+2*sizeof(DWORD);}
    void stamp(DWORD tick) noexcept {
        const DWORD hdr[]={request,tick};
        memcpy(wire(),hdr,sizeof(hdr));
    }
    void blank() noexcept {
        memset(wire(),0,2*sizeof(DWORD));
        memset(data(),16,pixels);memset(data()+pixels,128,pixels/2);
    }
    bool ready() const noexcept {
        DWORD hdr[2]{};
        memcpy(hdr,bytes.data(),sizeof(hdr));
        return hdr[0]==request && GetTickCount()-hdr[1]<=maxDelay;
    }
};

inline std::wstring pipeName(const GUID& id){
    if(id==GUID_NULL)return {};
    wchar_t value[40]{};
    if(!StringFromGUID2(id,value,40))return {};
    return std::wstring(L"\\\\.\\pipe\\VeilLink.Capture.")+value;
}
struct Handle {
    HANDLE h=nullptr;
    Handle()=default;
    explicit Handle(HANDLE value):h(value){}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    ~Handle(){reset();}
    bool valid() const noexcept {return h && h!=INVALID_HANDLE_VALUE;}
    void reset(HANDLE value=nullptr) noexcept {if(valid())CloseHandle(h);h=value;}
};

// Never let an idle or disappearing client strand an MF work queue.
// Finish cancellation before the overlapped buffer goes out of scope.
inline bool complete(HANDLE io,OVERLAPPED& op,HANDLE stop,DWORD timeout,DWORD* bytes){
    HANDLE events[]{op.hEvent,stop};
    DWORD result=WaitForMultipleObjects(stop?2u:1u,events,FALSE,timeout);
    if(result!=WAIT_OBJECT_0){
        CancelIoEx(io,&op);
        GetOverlappedResult(io,&op,bytes,TRUE);
        return false;
    }
    return GetOverlappedResult(io,&op,bytes,FALSE)!=FALSE;
}
inline bool transfer(HANDLE io,HANDLE event,bool send,void* data,DWORD size,DWORD timeout,HANDLE stop=nullptr){
    OVERLAPPED op{};op.hEvent=event;
    ResetEvent(event);
    DWORD bytes=0;
    BOOL ok=send?WriteFile(io,data,size,&bytes,&op):ReadFile(io,data,size,&bytes,&op);
    if(!ok && (GetLastError()!=ERROR_IO_PENDING || !complete(io,op,stop,timeout,&bytes)))return false;
    return bytes==size;
}

class FrameClient {
    Handle pipe;
    Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    std::wstring name;
public:
    void configure(const GUID& id){pipe.reset();name=pipeName(id);}
    void reset(){pipe.reset();}
    void fetch(Packet& packet,HANDLE stop){
        DWORD word=request;
        if(!name.empty() && event.valid()){
            // Do not grant the desktop process impersonation rights.
            if(!pipe.valid())pipe.reset(CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,
                OPEN_EXISTING,FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_ANONYMOUS,nullptr));
            if(pipe.valid() &&
               transfer(pipe.h,event.h,true,&word,sizeof(word),25,stop) &&
               transfer(pipe.h,event.h,false,packet.wire(),packet.length(),100,stop)){
                if(!packet.ready())packet.blank();
                return;
            }
        }
        pipe.reset();packet.blank();
    }
};
}
