// VeilLink capture-only WaveRT miniport for Windows 11 x64.
#define INITGUID
#include <portcls.h>
void __cdecl operator delete(void* p,size_t) noexcept{if(p)ExFreePool(p);}
#include "../pcm.h"
#include "../protocol.h"
inline void* __cdecl operator new(size_t,void* p) noexcept{return p;}
namespace {
using namespace veilmic;
#define METHOD STDMETHODIMP_(NTSTATUS)
#define OBJECT(Class,Iid,Base) \
    LONG refs=1; \
    STDMETHODIMP_(ULONG) AddRef() override {return InterlockedIncrement(&refs);} \
    STDMETHODIMP_(ULONG) Release() override { \
        LONG n=InterlockedDecrement(&refs); \
        if(!n){this->~Class();ExFreePool(this);}return n; \
    } \
    METHOD QueryInterface(REFIID id,PVOID* out) override { \
        *out=nullptr; \
        if(id!=IID_IUnknown && id!=Iid && id!=Base)return STATUS_NOINTERFACE; \
        *out=this;AddRef();return STATUS_SUCCESS; \
    }
struct Guard {
    KSPIN_LOCK* lock;
    KIRQL old;
    explicit Guard(KSPIN_LOCK* l):lock(l){KeAcquireSpinLock(lock,&old);}
    ~Guard(){KeReleaseSpinLock(lock,old);}
};
struct Input {
    KSPIN_LOCK lock{};
    Buffer queue{};
    ULONGLONG last=0;
    ULONG epoch=0;
    void put(const Frame* data,unsigned n){
        Guard hold(&lock);
        auto now=KeQueryInterruptTime();
        if(!n || now-last>expiryMs*10000ull){
            RtlSecureZeroMemory(&queue,sizeof(queue));++epoch;
        }
        if(n)queue.push(data,n);
        last=n?now:0;
    }
};
KSDATARANGE analog={sizeof(KSDATARANGE),0,0,0,STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)};
KSDATARANGE_AUDIO pcm={{sizeof(KSDATARANGE_AUDIO),0,0,0,STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)},2,16,16,rate,rate};
PKSDATARANGE bridge[]={&analog},host[]={&pcm.DataRange};
PCPIN_DESCRIPTOR topoPins[]={
    {0,0,0,nullptr,{0,nullptr,0,nullptr,1,bridge,KSPIN_DATAFLOW_IN,KSPIN_COMMUNICATION_NONE,&KSNODETYPE_MICROPHONE}},
    {0,0,0,nullptr,{0,nullptr,0,nullptr,1,bridge,KSPIN_DATAFLOW_OUT,KSPIN_COMMUNICATION_NONE,&KSCATEGORY_AUDIO}}
};
PCPIN_DESCRIPTOR wavePins[]={
    {0,0,0,nullptr,{0,nullptr,0,nullptr,1,bridge,KSPIN_DATAFLOW_IN,KSPIN_COMMUNICATION_NONE,&KSCATEGORY_AUDIO}},
    {1,1,0,nullptr,{0,nullptr,0,nullptr,1,host,KSPIN_DATAFLOW_OUT,KSPIN_COMMUNICATION_SINK,&KSCATEGORY_AUDIO}}
};
PCNODE_DESCRIPTOR adc={0,nullptr,&KSNODETYPE_ADC,nullptr};
PCCONNECTION_DESCRIPTOR connections[]={{PCFILTER_NODE,0,0,1},{0,0,PCFILTER_NODE,1}};
PCCONNECTION_DESCRIPTOR wire={PCFILTER_NODE,0,PCFILTER_NODE,1};
NTSTATUS inject(PPCPROPERTY_REQUEST r);
NTSTATUS proposeFormat(PPCPROPERTY_REQUEST request);
PCPROPERTY_ITEM controls[]={
    {&control,veilmic::send,KSPROPERTY_TYPE_SET,inject},
    {&control,reset,KSPROPERTY_TYPE_SET,inject},
    {&KSPROPSETID_Pin,KSPROPERTY_PIN_PROPOSEDATAFORMAT,KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT,proposeFormat}
};
DEFINE_PCAUTOMATION_TABLE_PROP(automation,controls);
PCFILTER_DESCRIPTOR topology={0,nullptr,sizeof(PCPIN_DESCRIPTOR),2,topoPins,sizeof(PCNODE_DESCRIPTOR),0,nullptr,1,&wire};
PCFILTER_DESCRIPTOR wave={0,&automation,sizeof(PCPIN_DESCRIPTOR),2,wavePins,sizeof(PCNODE_DESCRIPTOR),1,&adc,2,connections};
KSDATAFORMAT_WAVEFORMATEXTENSIBLE format={
    {sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE),0,4,0,STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
        STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)},
    {{WAVE_FORMAT_EXTENSIBLE,2,rate,rate*4,4,16,22},{16},3,STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM)}
};
bool valid(PKSDATAFORMAT f){
    if(!f || f->FormatSize<sizeof(KSDATAFORMAT)+sizeof(WAVEFORMATEX) ||
        f->MajorFormat!=KSDATAFORMAT_TYPE_AUDIO || f->SubFormat!=KSDATAFORMAT_SUBTYPE_PCM ||
        f->Specifier!=KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)return false;
    auto& ex=reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEXTENSIBLE>(f)->WaveFormatExt;
    auto& w=ex.Format;
    if(w.nChannels!=2 || w.nSamplesPerSec!=rate || w.nAvgBytesPerSec!=rate*4 ||
        w.nBlockAlign!=4 || w.wBitsPerSample!=16)return false;
    return w.wFormatTag==WAVE_FORMAT_PCM || (w.wFormatTag==WAVE_FORMAT_EXTENSIBLE &&
        f->FormatSize>=sizeof(format) && w.cbSize==22 && ex.Samples.wValidBitsPerSample==16 &&
        ex.SubFormat==KSDATAFORMAT_SUBTYPE_PCM && ex.dwChannelMask==3);
}
NTSTATUS proposeFormat(PPCPROPERTY_REQUEST request){
    if(request->Verb==KSPROPERTY_TYPE_BASICSUPPORT){
        if(request->ValueSize<sizeof(ULONG)){
            request->ValueSize=sizeof(ULONG);
            return STATUS_BUFFER_TOO_SMALL;
        }
        *static_cast<PULONG>(request->Value)=KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
        request->ValueSize=sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if(request->Verb!=KSPROPERTY_TYPE_SET || request->InstanceSize<sizeof(ULONG) ||
       !request->Instance || *static_cast<const ULONG*>(request->Instance)!=1)
        return STATUS_INVALID_DEVICE_REQUEST;
    if(!request->Value || request->ValueSize<sizeof(KSDATAFORMAT))return STATUS_BUFFER_TOO_SMALL;
    auto proposed=static_cast<PKSDATAFORMAT>(request->Value);
    return proposed->FormatSize<=request->ValueSize && valid(proposed)?STATUS_SUCCESS:STATUS_NO_MATCH;
}
class Topology final:public IMiniportTopology {
public:
    OBJECT(Topology,IID_IMiniportTopology,IID_IMiniport)
    METHOD Init(PUNKNOWN,PRESOURCELIST,PPORTTOPOLOGY) override{return STATUS_SUCCESS;}
    METHOD GetDescription(PPCFILTER_DESCRIPTOR* out) override{*out=&topology;return STATUS_SUCCESS;}
    METHOD DataRangeIntersection(ULONG,PKSDATARANGE,PKSDATARANGE,ULONG,PVOID,PULONG) override{return STATUS_NOT_IMPLEMENTED;}
};
class Wave final:public IMiniportWaveRT {
public:
    Input audio;
    OBJECT(Wave,IID_IMiniportWaveRT,IID_IMiniport)
    METHOD Init(PUNKNOWN,PRESOURCELIST,PPORTWAVERT) override{return STATUS_SUCCESS;}
    METHOD GetDescription(PPCFILTER_DESCRIPTOR* out) override{*out=&wave;return STATUS_SUCCESS;}
    METHOD GetDeviceDescription(PDEVICE_DESCRIPTION d) override{
        *d={};d->Version=DEVICE_DESCRIPTION_VERSION2;d->InterfaceType=Internal;
        d->Master=d->ScatterGather=d->Dma32BitAddresses=TRUE;d->MaximumLength=rate*4;
        return STATUS_SUCCESS;
    }
    METHOD DataRangeIntersection(ULONG pin,PKSDATARANGE range,PKSDATARANGE,ULONG len,PVOID out,PULONG bytes) override{
        if(pin!=1 || !range || range->FormatSize<sizeof(KSDATARANGE_AUDIO))return STATUS_NO_MATCH;
        auto a=reinterpret_cast<PKSDATARANGE_AUDIO>(range);
        if(a->MaximumChannels<2 || a->MinimumBitsPerSample>16 || a->MaximumBitsPerSample<16 ||
           a->MinimumSampleFrequency>rate || a->MaximumSampleFrequency<rate)return STATUS_NO_MATCH;
        *bytes=sizeof(format);
        if(!len)return STATUS_BUFFER_OVERFLOW;
        if(!out || len<sizeof(format))return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(out,&format,sizeof(format));return STATUS_SUCCESS;
    }
    METHOD NewStream(PMINIPORTWAVERTSTREAM*,PPORTWAVERTSTREAM,ULONG,BOOLEAN,PKSDATAFORMAT) override;
};
NTSTATUS inject(PPCPROPERTY_REQUEST r){
    if(!r || !r->Irp || !r->MajorTarget || !r->PropertyItem || r->Verb!=KSPROPERTY_TYPE_SET)
        return STATUS_INVALID_DEVICE_REQUEST;
    auto access=IoValidateDeviceIoControlAccess(r->Irp,FILE_WRITE_DATA);
    if(!NT_SUCCESS(access))return access;
    auto n=r->InstanceSize;
    if(r->PropertyItem->Id==reset)n=0;
    else if(!n || n%sizeof(Frame) || n>maxFrames*sizeof(Frame) || !r->Instance)return STATUS_INVALID_PARAMETER;
    auto w=static_cast<Wave*>(r->MajorTarget);
    w->audio.put(static_cast<const Frame*>(r->Instance),n/sizeof(Frame));
    r->ValueSize=0;return STATUS_SUCCESS;
}
class Stream final : public IMiniportWaveRTStreamNotification, public IMiniportWaveRTInputStream {
    Wave* owner;
    PPORTWAVERTSTREAM port;
    PEX_TIMER timer;
    PMDL mdl=nullptr;
    Frame* frames=nullptr;
    PKEVENT notifications[4]{};
    ULONG length=0, packetFrames=0, epoch=0;
    ULONGLONG tick=0, qpcAtRun=0, qpcFrequency=0, framesAtRun=0;
    ULONGLONG captured=0, nextRead=0, cursor=~0ull;
    bool running=false;
    LONG refs=1;

    static VOID tickTimer(PEX_TIMER, PVOID context) {
        auto self=static_cast<Stream*>(context);
        Guard hold(&self->owner->audio.lock);
        self->advance();
    }
    void advance() {
        if(!running || !frames)return;
        auto& audio=owner->audio;
        ULONGLONG qpc;
        const ULONGLONG now=KeQueryInterruptTimePrecise(&qpc);
        auto target=framesAtRun+(now-tick)*48/10000;
        // Leave the next packet untouched while the audio engine reads
        // the last completed packet. Publish whole packets at a time.
        if(packetFrames)target-=target%packetFrames;
        if(target<=captured)return;

        auto previous=captured;
        if(target-previous>length){
            previous=target-length;
            cursor=~0ull;
        }
        if(epoch!=audio.epoch){epoch=audio.epoch;cursor=~0ull;}
        while(previous<target){
            ULONG offset=ULONG(previous%length);
            ULONG count=ULONG(min(target-previous,ULONGLONG(length-offset)));
            if(audio.last && now-audio.last<=expiryMs*10000ull)
                audio.queue.read(cursor,frames+offset,count);
            else
                RtlZeroMemory(frames+offset,count*sizeof(Frame));
            previous+=count;
        }
        captured=target;
        if(packetFrames)for(auto event:notifications)if(event)KeSetEvent(event,IO_NO_INCREMENT,FALSE);
    }

    METHOD allocate(ULONG count, bool notify, ULONG requested, PMDL* out, PULONG size, PULONG offset,
                    MEMORY_CACHING_TYPE* cache) {
        if(requested<sizeof(Frame)*count || requested>rate*sizeof(Frame) || mdl)
            return STATUS_INVALID_PARAMETER;
        ULONG unit=ULONG(sizeof(Frame))*count;
        ULONG bytes=requested-requested%unit;
        PHYSICAL_ADDRESS high;
        high.QuadPart=MAXLONGLONG;
        auto pages=port->AllocatePagesForMdl(high,bytes);
        if(!pages)return STATUS_INSUFFICIENT_RESOURCES;
        if(MmGetMdlByteCount(pages)<bytes){
            port->FreePagesFromMdl(pages);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        auto base=port->MapAllocatedPages(pages,MmCached);
        if(!base){
            port->FreePagesFromMdl(pages);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        RtlZeroMemory(base,bytes);
        Guard hold(&owner->audio.lock);
        mdl=pages;
        frames=static_cast<Frame*>(base);
        length=bytes/sizeof(Frame);
        packetFrames=notify ? length/count : 0;
        *out=pages;
        *size=bytes;
        *offset=MmGetMdlByteOffset(pages);
        *cache=MmCached;
        return STATUS_SUCCESS;
    }

public:
    Stream(Wave* wavePort, PPORTWAVERTSTREAM portStream)
        : owner(wavePort), port(portStream),
          timer(ExAllocateTimer(tickTimer,this,EX_TIMER_HIGH_RESOLUTION)) {
        owner->AddRef();
    }
    ~Stream(){
        if(timer)ExDeleteTimer(timer,TRUE,TRUE,nullptr);
        if(mdl)FreeAudioBuffer(mdl,0);
        owner->Release();
    }
    bool ready() const {return timer!=nullptr;}
    STDMETHODIMP_(ULONG) AddRef() override {return InterlockedIncrement(&refs);}
    STDMETHODIMP_(ULONG) Release() override {
        LONG remaining=InterlockedDecrement(&refs);
        if(!remaining){this->~Stream();ExFreePool(this);}
        return remaining;
    }
    METHOD QueryInterface(REFIID id, PVOID* out) override {
        *out=nullptr;
        if(id==IID_IMiniportWaveRTStreamNotification)
            *out=static_cast<IMiniportWaveRTStreamNotification*>(this);
        else if(id==IID_IUnknown || id==IID_IMiniportWaveRTStream)
            *out=static_cast<IMiniportWaveRTStream*>(this);
        else if(id==IID_IMiniportWaveRTInputStream)
            *out=static_cast<IMiniportWaveRTInputStream*>(this);
        else return STATUS_NOINTERFACE;
        AddRef();
        return STATUS_SUCCESS;
    }
    METHOD SetFormat(PKSDATAFORMAT requested) override {
        return valid(requested)?STATUS_SUCCESS:STATUS_NO_MATCH;
    }
    METHOD SetState(KSSTATE state) override {
        Guard hold(&owner->audio.lock);
        if(state==KSSTATE_RUN && !running){
            if(!frames)return STATUS_INVALID_DEVICE_STATE;
            tick=KeQueryInterruptTimePrecise(&qpcAtRun);
            LARGE_INTEGER frequency;
            KeQueryPerformanceCounter(&frequency);
            qpcFrequency=frequency.QuadPart;
            framesAtRun=captured;
            cursor=~0ull;
            running=true;
            ExSetTimer(timer,-20000,20000,nullptr);
        }else if(state!=KSSTATE_RUN){
            running=false;
            ExCancelTimer(timer,nullptr);
            if(state==KSSTATE_STOP){
                captured=nextRead=0;
                if(frames)RtlSecureZeroMemory(frames,length*sizeof(Frame));
            }else if(packetFrames){
                nextRead=captured/packetFrames;
            }
        }
        return STATUS_SUCCESS;
    }
    METHOD AllocateAudioBuffer(ULONG requested, PMDL* out, PULONG size,
                               PULONG offset, MEMORY_CACHING_TYPE* cache) override {
        return allocate(1,false,requested,out,size,offset,cache);
    }
    METHOD AllocateBufferWithNotification(ULONG count, ULONG requested, PMDL* out,
                                          PULONG size, PULONG offset, MEMORY_CACHING_TYPE* cache) override {
        if(count!=1 && count!=2)return STATUS_INVALID_PARAMETER;
        return allocate(count,true,requested,out,size,offset,cache);
    }
    STDMETHODIMP_(VOID) FreeAudioBuffer(PMDL pages, ULONG) override {
        Frame* base;
        {
            Guard hold(&owner->audio.lock);
            if(!pages || pages!=mdl)return;
            base=frames;
            RtlSecureZeroMemory(base,length*sizeof(Frame));
            frames=nullptr;
            mdl=nullptr;
            length=packetFrames=0;
        }
        port->UnmapAllocatedPages(base,pages);
        port->FreePagesFromMdl(pages);
    }
    STDMETHODIMP_(VOID) FreeBufferWithNotification(PMDL pages, ULONG bytes) override {
        FreeAudioBuffer(pages,bytes);
    }
    METHOD RegisterNotificationEvent(PKEVENT event) override {
        Guard hold(&owner->audio.lock);
        if(!event)return STATUS_INVALID_PARAMETER;
        for(auto registered:notifications)if(registered==event)return STATUS_OBJECT_NAME_COLLISION;
        for(auto& registered:notifications){
            if(!registered){registered=event;return STATUS_SUCCESS;}
        }
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    METHOD UnregisterNotificationEvent(PKEVENT event) override {
        Guard hold(&owner->audio.lock);
        if(!event)return STATUS_INVALID_PARAMETER;
        for(auto& registered:notifications){
            if(registered==event){registered=nullptr;return STATUS_SUCCESS;}
        }
        return STATUS_NOT_FOUND;
    }
    METHOD GetPosition(PKSAUDIO_POSITION out) override {
        Guard hold(&owner->audio.lock);
        out->PlayOffset=out->WriteOffset=length ? (captured%length)*sizeof(Frame) : 0;
        return STATUS_SUCCESS;
    }
    METHOD GetReadPacket(PULONG number, DWORD* flags, ULONG64* qpc, BOOL* more) override {
        Guard hold(&owner->audio.lock);
        if(!running || !packetFrames)return STATUS_DEVICE_NOT_READY;
        auto completed=captured/packetFrames;
        if(nextRead>=completed)return STATUS_DEVICE_NOT_READY;
        auto available=length/packetFrames;
        if(completed-nextRead>available)nextRead=completed-available;
        const auto fromRun=nextRead*packetFrames-framesAtRun;
        *number=ULONG(nextRead++);
        *flags=0;
        *qpc=qpcAtRun+(fromRun/rate)*qpcFrequency+(fromRun%rate)*qpcFrequency/rate;
        *more=nextRead<completed;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(VOID) GetHWLatency(KSRTAUDIO_HWLATENCY* latency) override {*latency={};}
    METHOD GetPositionRegister(KSRTAUDIO_HWREGISTER*) override {return STATUS_NOT_SUPPORTED;}
    METHOD GetClockRegister(KSRTAUDIO_HWREGISTER*) override {return STATUS_NOT_SUPPORTED;}
};
template<class T,class... Args> T* create(Args... args){
    void* memory=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(T),'MLVV');
    return memory?new(memory) T(args...):nullptr;
}
METHOD Wave::NewStream(PMINIPORTWAVERTSTREAM* out,PPORTWAVERTSTREAM p,ULONG pin,BOOLEAN capture,PKSDATAFORMAT f){
    *out=nullptr;
    if(!p || pin!=1 || !capture || !valid(f))return STATUS_NO_MATCH;
    auto stream=create<Stream>(this,p);
    if(!stream)return STATUS_INSUFFICIENT_RESOURCES;
    if(!stream->ready()){stream->Release();return STATUS_INSUFFICIENT_RESOURCES;}
    *out=stream;
    return STATUS_SUCCESS;
}
NTSTATUS subdevice(PDEVICE_OBJECT dev,PIRP irp,PRESOURCELIST res,PWSTR name,REFCLSID id,PUNKNOWN mini,PPORT* port){
    if(!mini)return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS s=PcNewPort(port,id);
    if(NT_SUCCESS(s))s=(*port)->Init(dev,irp,mini,nullptr,res);
    mini->Release();
    if(NT_SUCCESS(s))s=PcRegisterSubdevice(dev,name,*port);
    return s;
}
NTSTATUS begin(PDEVICE_OBJECT dev,PIRP irp,PRESOURCELIST res){
    PPORT top=nullptr,wav=nullptr;
    WCHAR topoName[]=L"Topology",waveName[]=L"Wave";
    auto s=subdevice(dev,irp,res,topoName,CLSID_PortTopology,create<Topology>(),&top);
    if(NT_SUCCESS(s))s=subdevice(dev,irp,res,waveName,CLSID_PortWaveRT,create<Wave>(),&wav);
    if(NT_SUCCESS(s))s=PcRegisterPhysicalConnection(dev,top,1,wav,0);
    if(wav)wav->Release();
    if(top)top->Release();
    return s;
}
NTSTATUS add(PDRIVER_OBJECT driver,PDEVICE_OBJECT device){
    return PcAddAdapterDevice(driver,device,begin,2,0);
}
}
extern "C" DRIVER_INITIALIZE DriverEntry;
extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver,PUNICODE_STRING path){
    return PcInitializeAdapterDriver(driver,path,add);
}
