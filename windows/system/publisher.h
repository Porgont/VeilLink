#pragma once
#include "contract.h"
#include "bus.h"
#include <libyuv.h>
#include <sddl.h>
#include <atomic>
#include <vector>
#include <memory>
#include <thread>

namespace veil::systemcam {
enum class State:int {Off, Starting, Ready, InUse, NoVideo, Restricted, Cut, Busy, Unavailable, Error, Stopping,
                      Waiting};
inline bool active(State state) noexcept {
    return state==State::Ready || state==State::InUse || state==State::Waiting;
}

// Nothing is sent until a reader requests a sample. The user must start this
// output again after a stop, lock or change of route or access policy.
class Publisher {
    Mapping source;
    DWORD epoch=0;
    VideoMode mode;
    LONG lastSeq=0;
    bool cached=false;
    Handle pipe;
    Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    Handle cancel{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    std::unique_ptr<Packet> packet;
    std::vector<BYTE> scratch;
    std::thread server;
    std::atomic<State> result{State::Off};
    std::atomic<DWORD> served{0};
    std::atomic<DWORD> last{0};

    State gate(bool opening=false) const noexcept {
        if(!source.bus)return State::NoVideo;
        const auto& b=*source.bus;
        if(b.allowed[0])return State::Restricted;
        if(epoch!=b.privacyEpoch)return State::Cut;
        if(b.tag!=systemVersion || !dimensions(b.w,b.h))return State::NoVideo;
        // Opening requires live input. Once started, keep this device and
        // its media type through arbitrarily long gaps, never a stale frame.
        const auto tick=b.frameTime;
        MemoryBarrier();
        const auto age=GetTickCount64()-tick;
        if(opening)return b.enabled && age<=expiryMs?State::Ready:State::NoVideo;
        return b.enabled && age<=maxDelay?State::Ready:State::Waiting;
    }
    bool picture() noexcept {
        const auto& b=*source.bus;
        for(int i=0;i<4;++i){
            LONG seq=b.seq;MemoryBarrier();
            if(seq&1){Sleep(1);continue;}
            int sw=int(b.w),sh=int(b.h);
            DWORD tick=b.tick;
            if(!dimensions(sw,sh)||gate()!=State::Ready)return false;
            if(cached && seq==lastSeq && packet->ready())return true;
            cached=false;
            const int size=sw*sh,width=int(mode.width),height=int(mode.height),area=int(mode.area());
            const BYTE* planes=b.planes;
            int rc=0;
            if(sw!=width || sh!=height){
                double scale=std::min(double(width)/sw,double(height)/sh);
                int w=std::max(2,int(scale*sw)&~1),h=std::max(2,int(scale*sh)&~1);
                int x=((width-w)/2)&~1,y=((height-h)/2)&~1,uv=y/2*(width/2)+x/2;
                // Native-size output needs only one NV12 buffer.
                if(scratch.empty()){
                    try{scratch.resize(mode.frameBytes());}catch(...){return false;}
                }
                auto* base=scratch.data();
                if(w!=width || h!=height){
                    memset(base,16,area);memset(base+area,128,area/2);
                }
                rc=libyuv::I420Scale(planes,sw,planes+size,sw/2,planes+size+size/4,sw/2,
                    sw,sh,base+y*width+x,width,base+area+uv,width/2,base+area+area/4+uv,width/2,
                    w,h,libyuv::kFilterBilinear);
                planes=base;
            }
            if(rc || libyuv::I420ToNV12(planes,width,planes+area,width/2,planes+area+area/4,width/2,
                    packet->data(),width,packet->data()+area,width,width,height))return false;
            MemoryBarrier();
            if(seq!=b.seq)continue;
            if(gate()!=State::Ready)return false;
            packet->stamp(tick);
            lastSeq=seq;cached=packet->ready();
            return cached;
        }
        return false;
    }
    bool connect() noexcept {
        OVERLAPPED op{};op.hEvent=event.h;
        ResetEvent(event.h);
        DWORD n=0;
        if(!ConnectNamedPipe(pipe.h,&op)){
            auto err=GetLastError();
            if(err!=ERROR_PIPE_CONNECTED &&
               (err!=ERROR_IO_PENDING || !complete(pipe.h,op,cancel.h,300,&n)))return false;
        }
#if !defined(VEILLINK_TEST_BUS) || defined(VEILLINK_TEST_FRAME_SERVER)
        // The system camera is hosted by Windows in the services session.
        ULONG session=~0u;
        if(!GetNamedPipeClientSessionId(pipe.h,&session)||session!=0)return false;
#endif
        return true;
    }
    void run() noexcept {
        State check=State::Ready;
        bool blank=false;
        while(WaitForSingleObject(cancel.h,0)==WAIT_TIMEOUT){
            check=gate();
            if(!active(check))break;
            if(connect()){
                while(WaitForSingleObject(cancel.h,0)==WAIT_TIMEOUT){
                    DWORD code=0;
                    if(!transfer(pipe.h,event.h,false,&code,sizeof(code),std::max<DWORD>(350,2000/mode.fps),cancel.h)||code!=request)break;
                    check=gate();
                    if(!active(check))break;
                    // A reconnect can finish during conversion. Do not
                    // send pixels from the previous connection in that case.
                    const auto input=source.bus->inputEpoch;
                    MemoryBarrier();
                    bool ok=false;
                    if(check==State::Ready){blank=false;ok=picture();}
                    check=gate();
                    if(!active(check) || WaitForSingleObject(cancel.h,0)!=WAIT_TIMEOUT)break;
                    MemoryBarrier();
                    if(!ok || check!=State::Ready || input!=source.bus->inputEpoch){
                        cached=false;ok=false;
                        if(!blank){packet->blank();blank=true;}
                    }
                    if(!transfer(pipe.h,event.h,true,packet->wire(),packet->length(),125,cancel.h))break;
                    if(ok){last=GetTickCount();++served;}
                }
            }
            DisconnectNamedPipe(pipe.h);
            if(!active(check))break;
        }
        result=active(check)?State::Off:check;
        if(!scratch.empty())SecureZeroMemory(scratch.data(),scratch.size());
    }
public:
    ~Publisher(){close();}
    State open(const GUID& id,VideoMode selected=VideoMode{}){
        close();
        if(!selected.valid())return result=State::Error;
        mode=selected;cached=false;
        if(!event.valid()||!cancel.valid()||id==GUID_NULL)return result=State::Error;
        if(!source.open(false))return result=State::NoVideo;
        epoch=source.bus->privacyEpoch;
        auto check=gate(true);
        if(check!=State::Ready)return result=check;
        auto name=pipeName(id);
        if(name.empty())return result=State::Error;
        PSECURITY_DESCRIPTOR sd=nullptr;
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;GA;;;OW)(A;;GA;;;SY)(A;;GRGW;;;LS)",SDDL_REVISION_1,&sd,nullptr))
            return result=State::Error;
        SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
        pipe.reset(CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_OVERLAPPED|FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,
            std::min<DWORD>(mode.wireBytes(),1024u*1024u),64,150,&sa));
        LocalFree(sd);
        if(!pipe.valid())return result=State::Busy;
        try{
            packet=std::make_unique<Packet>(mode);
            scratch.clear();
            served=0;last=0;
            ResetEvent(cancel.h);
            result=State::Ready;
            server=std::thread(&Publisher::run,this);
        }catch(...){close();return result=State::Error;}
        return result.load();
    }
    State status() const noexcept {
        State s=result;
        if(s==State::Ready){
            s=gate();
            if(s==State::Ready && served!=0 && GetTickCount()-last.load()<750)return State::InUse;
        }
        return s;
    }
    DWORD count() const noexcept {return served;}
    void close() noexcept {
        if(cancel.valid())SetEvent(cancel.h);
        if(server.joinable())server.join();
        pipe.reset();packet.reset();
        result=State::Off;
    }
};
}
