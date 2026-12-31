#include "session.h"

namespace {
using namespace veil::systemcam;
std::atomic<State> status{State::Off};
std::atomic<DWORD> frames{0};
std::atomic<LONG> error{S_OK};
std::atomic<bool> running{false};

State transmit(HANDLE stop,VideoMode mode){
#ifdef VEILLINK_TEST_BUS
    Handle mutex{CreateMutexW(nullptr,FALSE,nullptr)};
#else
    Handle mutex{CreateMutexW(nullptr,FALSE,L"Local\\VeilLink.SystemCamera.Session.1")};
#endif
    if(!mutex.valid())return State::Error;
    DWORD acquired=WaitForSingleObject(mutex.h,0);
    if(acquired!=WAIT_OBJECT_0 && acquired!=WAIT_ABANDONED)return State::Busy;
    struct Unlock {
        HANDLE h;
        ~Unlock(){ReleaseMutex(h);}
    } unlock{mutex.h};
    if(WaitForSingleObject(stop,0)!=WAIT_TIMEOUT)return State::Off;
    Session session;
    State current=session.open(mode);
    error=session.lastError();
    while(current==State::Ready || current==State::InUse){
        status=current;frames=session.count();
        if(WaitForSingleObject(stop,25)!=WAIT_TIMEOUT){current=State::Off;break;}
        current=session.status();
    }
    status=State::Stopping;
    session.close();
    return current;
}
}

// Called on a dedicated receiver thread. Registration and camera removal can
// take a while on Windows, so never block the UI or decoder on them.
extern "C" __declspec(dllexport) int __cdecl vl_system_run_mode(HANDLE stop,UINT32 width,UINT32 height,UINT32 fps){
    using namespace veil::systemcam;
    const VideoMode mode{width,height,fps};
    if(!stop || !mode.valid()){error=E_INVALIDARG;return int(State::Error);}
    if(running.exchange(true))return int(State::Busy);
    error=S_OK;frames=0;status=State::Starting;
    State finalState=State::Error;
    auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(SUCCEEDED(hr)){
        hr=MFStartup(MF_VERSION);
        if(SUCCEEDED(hr)){
            try{finalState=transmit(stop,mode);}
            catch(...){hr=E_OUTOFMEMORY;}
            MFShutdown();
        }
        CoUninitialize();
    }
    if(FAILED(hr))error=hr;
    status=finalState;running=false;
    return int(finalState);
}
extern "C" __declspec(dllexport) int __cdecl vl_system_status(DWORD* count,LONG* hr){
    if(count)*count=frames;
    if(hr)*hr=error;
    return int(status.load());
}
