#ifndef VEILLINK_TEST_BUS
#error Use an isolated mapping only
#endif
#include "../windows/bridge/obs.h"
#include <cstdio>
#include <stdexcept>
#include <chrono>
using namespace veil;
using S=ObsOutput::State;
#define TEST(x) do{if(!(x))throw std::runtime_error(#x);}while(0)
namespace {
void feed(Bus& b,int w,int h){
    int n=w*h;
    b.begin();
    b.w=w;b.h=h;b.enabled=1;b.tag=version;
    memset(b.planes,81,n);memset(b.planes+n,90,n/4);memset(b.planes+n+n/4,240,n/4);
    b.tick=GetTickCount();b.end();
}
struct Reader{
    HANDLE mapping;
    const BYTE* mem;
    Reader(){
        mapping=OpenFileMappingW(FILE_MAP_READ,FALSE,ObsOutput::channel());
        TEST(mapping);
        mem=static_cast<const BYTE*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
        TEST(mem);
    }
    ~Reader(){UnmapViewOfFile(mem);CloseHandle(mapping);}
    uint32_t word(int i)const{return reinterpret_cast<volatile const uint32_t*>(mem)[i];}
    const BYTE* plane(int i)const{return mem+word(i+3)+32;}
    void cleared(){
        for(int i=0;i<200 && word(2)!=3;++i)Sleep(3);
        TEST(word(2)==3);
        for(int i=0;i<3;++i){
            auto y=plane(i);
            TEST(std::all_of(y,y+640*480,[](BYTE v){return v==16;}));
            TEST(std::all_of(y+640*480,y+640*480*3/2,[](BYTE v){return v==128;}));
        }
    }
    void active(bool light,bool portrait){
        for(int i=0;i<200 && word(1)<4;++i)Sleep(3);
        TEST(word(2)==2 && word(1)>=4);
        TEST(word(7)==640 && word(8)==480 && word(10)==(light?500000u:333333u));
        auto y=plane(word(1)%3);
        printf("luma %d edge %d chroma %d %d portrait %d\n",y[240*640+320],y[240*640+8],y[640*480+120*640+320],y[640*480+120*640+321],int(portrait));
        // Fractional resampling can round a constant studio value down by one.
        TEST(abs(y[240*640+320]-81)<=1 && y[240*640+8]==(portrait?16:81));
        auto uv=y+640*480+120*640+320;
        TEST(abs(uv[0]-90)<=1 && abs(uv[1]-240)<=1);
    }
};
unsigned long long cpu(){
    FILETIME a,b,c,d;GetProcessTimes(GetCurrentProcess(),&a,&b,&c,&d);
    return (uint64_t(c.dwHighDateTime+d.dwHighDateTime)<<32)+c.dwLowDateTime+d.dwLowDateTime;
}
void test(){
    TEST(wcsstr(ObsOutput::channel(),L"VeilLink.Test."));
    Mapping mapping;TEST(mapping.open(true));auto& bus=*mapping.bus;
    ObsOutput out;
    TEST(out.open(true)==S::NoSource);
    feed(bus,720,1280);
    bus.tag=systemVersion;TEST(out.open(true)==S::NoSource);
    bus.tag=version;
    wcscpy_s(bus.allowed,L"protected");TEST(out.open(true)==S::Restricted);
    bus.allowed[0]=0;
    {
        TEST(out.open(true)==S::Running);
        Reader client;client.active(true,true);
        ObsOutput other;
        TEST(other.open(false)==S::Busy);
        auto start=std::chrono::steady_clock::now();
        auto cpuStart=cpu();auto seq=client.word(1);
        for(int i=0;i<60;++i){bus.begin();bus.tick=GetTickCount();bus.end();Sleep(16);}
        auto frames=client.word(1)-seq;
        double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        printf("Test 720x1280 -> NV12 640x480: %.1f fps, process CPU time %.3f ms/frame\n",
               frames/seconds,((cpu()-cpuStart)/10000.0)/std::max(frames,1u));
        TEST(frames>=10);
        bus.clear();client.cleared();out.close();
    }
    {
        feed(bus,640,480);TEST(out.open(false)==S::Running);
        Reader client;client.active(false,false);
        bus.begin();wcscpy_s(bus.allowed,L"protected");bus.end();
        client.cleared();out.close();
    }
    {
        bus.allowed[0]=0;
        feed(bus,640,480);TEST(out.open(true)==S::Running);
        Reader client;client.active(true,false);
        bus.begin();bus.tick=GetTickCount()-expiryMs-5;bus.end();
        client.cleared();out.close();
    }
    {
        feed(bus,640,480);TEST(out.open(true)==S::Running);
        Reader client;client.active(true,false);
        out.close();client.cleared();
    }
    {
        feed(bus,640,480);TEST(out.open(true)==S::Running);
        Reader client;client.active(true,false);
        bus.clear();feed(bus,640,480);
        client.cleared();out.close();
    }
    puts("OBS queue, direction, color, busy producer, privacy scope, lock, stale, stop and rapid reconnect passed");
}
}
int main(){
    try{test();return 0;}
    catch(const std::exception& e){fprintf(stderr,"Failed: %s\n",e.what());return 1;}
}
