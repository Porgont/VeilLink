#pragma once
#include "bus.h"
#include <libyuv.h>
#include <chrono>
#include <atomic>
#include <thread>
#include <vector>

namespace veil {
// Interop with the NV12 video queue of the installed OBS Virtual Camera.
// This is an optional, single-producer output. Nothing starts it at login.
// Layout: https://github.com/obsproject/obs-studio/blob/32.1.2/plugins/win-dshow/shared-memory-queue.c
class ObsOutput {
public:
    enum class State { Off, Running, NoSource, Restricted, Busy, Failed, Cut };
    static constexpr int width=640,height=480,area=width*height,bytes=area*3/2;
#ifdef VEILLINK_TEST_BUS
    static const wchar_t* channel(){
        static const auto name=L"Local\\VeilLink.Test.OBS."+std::to_wstring(GetCurrentProcessId());
        return name.c_str();
    }
#else
    static const wchar_t* channel(){return L"OBSVirtualCamVideo";}
#endif
private:
    struct Header {
        volatile LONG next,last,state;
        DWORD pos[3],type,w,h;
        uint64_t duration;
        DWORD reserved[8];
    };
    static_assert(sizeof(Header)==80 && offsetof(Header,duration)==40);
    static constexpr int slotSize=32+bytes,total=96+3*slotSize;
    Header* queue=nullptr;
    HANDLE output=nullptr;
    Mapping input;
    std::atomic<State> state{State::Off};
    std::thread worker;
    HANDLE stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::vector<BYTE> scaled,packet;
    DWORD epoch=0;
    uint64_t duration=500000;
    static BYTE* image(Header* q,int i){return reinterpret_cast<BYTE*>(q)+96+slotSize*i+32;}
    static void black(BYTE* dest){memset(dest,16,area);memset(dest+area,128,area/2);}
    void release(){
        if(queue){
            // Erase all slots, including previously displayed images retained
            // while an OBS camera consumer still has the mapping open.
            for(int i=0;i<3;++i)black(image(queue,i));
            MemoryBarrier();
            InterlockedExchange(&queue->state,3);
            UnmapViewOfFile(queue);queue=nullptr;
        }
        if(output){CloseHandle(output);output=nullptr;}
        if(!scaled.empty())SecureZeroMemory(scaled.data(),scaled.size());
        if(!packet.empty())SecureZeroMemory(packet.data(),packet.size());
    }
    State gate() const {
        if(!input.bus)return State::NoSource;
        auto& s=*input.bus;
        if(s.allowed[0])return State::Restricted;
        if(s.privacyEpoch!=epoch)return State::Cut;
        if(s.tag!=version || !s.enabled || GetTickCount()-s.tick>expiryMs || !dimensions(s.w,s.h))
            return State::NoSource;
        return State::Running;
    }
    bool reserve(){
        SetLastError(ERROR_SUCCESS);
        output=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,total,channel());
        DWORD result=GetLastError();
        if(!output || result==ERROR_ALREADY_EXISTS){
            if(output){CloseHandle(output);output=nullptr;}
            state=(result==ERROR_ALREADY_EXISTS || result==ERROR_ACCESS_DENIED)?State::Busy:State::Failed;
            return false;
        }
        queue=static_cast<Header*>(MapViewOfFile(output,FILE_MAP_WRITE,0,0,total));
        if(!queue){release();state=State::Failed;return false;}
        queue->state=1;queue->w=width;queue->h=height;queue->duration=duration;
        for(int i=0;i<3;++i){queue->pos[i]=96+i*slotSize;black(image(queue,i));}
        return true;
    }
    // Scale directly into a private scratch buffer. Discard if the publisher
    // changed mid-copy. Never expose a partially written frame in the queue.
    bool prepare(){
        auto& s=*input.bus;
        for(int attempt=0;attempt<4;++attempt){
            LONG seq=s.seq;MemoryBarrier();
            if(seq&1){Sleep(1);continue;}
            if(gate()!=State::Running)return false;
            int sw=s.w,sh=s.h;
            if(!dimensions(sw,sh))return false;
            int n=sw*sh;
            double factor=std::min(double(width)/sw,double(height)/sh);
            int w=std::max(2,int(sw*factor)&~1),h=std::max(2,int(sh*factor)&~1);
            int x=((width-w)/2)&~1,y=((height-h)/2)&~1;
            int uv=(y/2)*(width/2)+x/2;
            BYTE* a=scaled.data();
            black(a);
            int rc=libyuv::I420Scale(s.planes,sw,s.planes+n,sw/2,s.planes+n+n/4,sw/2,sw,sh,
                a+y*width+x,width,a+area+uv,width/2,a+area+area/4+uv,width/2,w,h,libyuv::kFilterBilinear);
            MemoryBarrier();
            if(s.seq!=seq)continue;
            if(rc || gate()!=State::Running)return false;
            return libyuv::I420ToNV12(a,width,a+area,width/2,a+area+area/4,width/2,
                packet.data(),width,packet.data()+area,width,width,height)==0;
        }
        return false;
    }
    State push(){
        bool ok=prepare();
        auto check=gate();
        if(check!=State::Running)return check;
        if(WaitForSingleObject(stop,0)!=WAIT_TIMEOUT)return State::Off;
        LONG seq=InterlockedIncrement(&queue->next);
        int slot=unsigned(seq)%3;
        BYTE* dest=image(queue,slot);
        if(ok)memcpy(dest,packet.data(),bytes);
        else black(dest);
        MemoryBarrier();
        check=gate();
        if(check!=State::Running){black(dest);return check;}
        auto now=std::chrono::steady_clock::now().time_since_epoch();
        uint64_t timestamp=std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
        memcpy(dest-32,&timestamp,sizeof(timestamp));
        InterlockedExchange(&queue->last,seq);
        InterlockedExchange(&queue->state,2);
        return State::Running;
    }
    void run(){
        using namespace std::chrono;
        const auto frame=nanoseconds(duration*100);
        auto next=steady_clock::now();
        State end=State::Off;
        while(WaitForSingleObject(stop,0)==WAIT_TIMEOUT){
            auto now=steady_clock::now();
            end=gate();
            if(end!=State::Running)break;
            if(now>=next){
                end=push();
                if(end!=State::Running)break;
                next+=frame;
                if(next<now)next=now+frame;
            }
            auto ms=duration_cast<milliseconds>(next-steady_clock::now()).count();
            if(WaitForSingleObject(stop,DWORD(std::clamp<int64_t>(ms,1,16)))!=WAIT_TIMEOUT)break;
        }
        release();
        state=end==State::Running?State::Off:end;
    }
public:
    ObsOutput()=default;
    ~ObsOutput(){close();if(stop)CloseHandle(stop);}
    State status() const {return state.load();}
    void close(){
        if(stop)SetEvent(stop);
        if(worker.joinable())worker.join();
        release();state=State::Off;
    }
    State open(bool light){
        close();
        if(!stop || !input.open(false))return state=State::NoSource;
        epoch=input.bus->privacyEpoch;
        State check=gate();
        if(check!=State::Running)return state=check;
        duration=light?500000:333333;
        ResetEvent(stop);
        try{
            scaled.resize(bytes);packet.resize(bytes);
            if(!reserve())return status();
            state=State::Running;
            worker=std::thread(&ObsOutput::run,this);
        }catch(...){release();state=State::Failed;}
        return status();
    }
};
}
