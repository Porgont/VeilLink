// Opt-in Windows integration test. Uses the installed media source, but a
// separate virtual device name and a process-local synthetic presentation.
#if !defined(VEILLINK_TEST_BUS) || !defined(VEILLINK_TEST_FRAME_SERVER)
#error Needs the isolated Windows integration test configuration
#endif
#include "../windows/system/session.h"
#include <cstdio>
using namespace veil::systemcam;
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    if((argc!=3 && argc!=5) || std::wstring(veil::busName).find(L"Local\\VeilLink.Test.Camera.")!=0)return 2;
    VideoMode mode;
    mode.fps=static_cast<UINT32>(atoi(argv[1]));
    if(argc==5){mode.width=static_cast<UINT32>(atoi(argv[3]));mode.height=static_cast<UINT32>(atoi(argv[4]));}
    if(!mode.valid())return 2;
    const auto width=mode.width,height=mode.height,area=mode.area(),fps=mode.fps;
    unsigned seconds=std::clamp(atoi(argv[2]),0,90);
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION)))return 3;
    int rc=0;
    {
        veil::Mapping fixture;
        if(!fixture.open(true))return 4;
        auto& bus=*fixture.bus;
        bus.begin();bus.tag=veil::systemVersion;bus.w=width;bus.h=height;bus.fps=fps;bus.allowed[0]=0;bus.enabled=1;
        memset(bus.planes,81,area);memset(bus.planes+area,90,area/4);memset(bus.planes+area*5/4,240,area/4);
        bus.tick=GetTickCount();bus.end();
        std::atomic<bool> done{false};
        std::thread feeder([&]{
            unsigned i=0;
            while(!done){
                bus.begin();bus.tick=GetTickCount();
                memset(bus.planes,((i++/4)&1)?145:81,width*std::min<UINT32>(32,height/4));bus.end();
                Sleep(1000/fps);
            }
        });
        Session session;
        State state=session.open(mode);
        printf("System device state=%d HRESULT=%08lx\n",int(state),session.lastError());
        if(state==State::Ready || state==State::InUse){
            if(!seconds){
                (void)getchar(); // The integration harness closes stdin after capture.
                printf("Served %lu frames\n",session.count());
            }
            for(unsigned i=0;i<seconds;i++){
                Sleep(1000);
                printf("Seconds %u frames %lu state %d\n",i+1,session.count(),int(session.status()));
            }
            if(!session.count())rc=5;
        }else rc=6;
        done=true;feeder.join();bus.clear();
        session.close();
    }
    MFShutdown();CoUninitialize();return rc;
}
