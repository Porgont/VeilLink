#include "pixels.h"
#include <libyuv.h>
#include <wincodec.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>
#include <wmcodecdsp.h>
#include <codecapi.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
namespace veil {
namespace {
#define TRY(op) do{HRESULT hr_=(op);if(FAILED(hr_))return hr_;}while(0)

class Jpeg final : public Encoder {
    Format f;
    ComPtr<IWICImagingFactory> factory;
    std::vector<BYTE> rgb;
    HRESULT encode(BYTE* dest,DWORD& length){
        ComPtr<IStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> props;
        TRY(CreateStreamOnHGlobal(nullptr,TRUE,&stream));
        TRY(factory->CreateEncoder(GUID_ContainerFormatJpeg,&GUID_VendorMicrosoft,&encoder));
        TRY(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
        TRY(encoder->CreateNewFrame(&frame,&props));
        wchar_t key[]=L"ImageQuality";
        PROPBAG2 option{}; option.pstrName=key;
        VARIANT quality{};quality.vt=VT_R4;quality.fltVal=0.85f;
        TRY(props->Write(1,&option,&quality));
        TRY(frame->Initialize(props.Get()));
        TRY(frame->SetSize(f.w,f.h));
        auto layout=GUID_WICPixelFormat24bppBGR;
        TRY(frame->SetPixelFormat(&layout));
        if(layout!=GUID_WICPixelFormat24bppBGR)return E_UNEXPECTED;
        TRY(frame->WritePixels(f.h,f.w*3,DWORD(rgb.size()),rgb.data()));
        TRY(frame->Commit());
        TRY(encoder->Commit());
        STATSTG stat{};
        TRY(stream->Stat(&stat,STATFLAG_NONAME));
        if(stat.cbSize.QuadPart<4 || stat.cbSize.QuadPart>f.size())return E_UNEXPECTED;
        TRY(stream->Seek({},STREAM_SEEK_SET,nullptr));
        TRY(stream->Read(dest,stat.cbSize.LowPart,&length));
        return length==stat.cbSize.LowPart && dest[0]==0xff && dest[1]==0xd8 &&
            dest[length-2]==0xff && dest[length-1]==0xd9?S_OK:E_UNEXPECTED;
    }
public:
    explicit Jpeg(Format format):f(format),rgb(f.w*f.h*3){}
    HRESULT init(){
        return CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
    }
    DWORD write(BYTE* dest,const BYTE* y) override {
        const int n=f.w*f.h;
        if(libyuv::I420ToRGB24(y,f.w,y+n,f.w/2,y+n+n/4,f.w/2,rgb.data(),f.w*3,f.w,f.h))return 0;
        DWORD used=0;
        return SUCCEEDED(encode(dest,used))?used:0;
    }
};

// Query synchronous software encoders only. A DirectShow consumer that uses
// raw video never instantiates an encoder or opens a GPU encoding session.
GUID mediaSubtype(Packing p){
    switch(p){
    case Packing::Avc:return MFVideoFormat_H264;
    case Packing::Hevc:return MFVideoFormat_HEVC;
    case Packing::Vp8:return MFVideoFormat_VP80;
    case Packing::Vp9:return MFVideoFormat_VP90;
    default:return GUID_NULL;
    }
}
ComPtr<IMFActivate> findEncoder(Packing p){
    MFT_REGISTER_TYPE_INFO src{MFMediaType_Video,MFVideoFormat_NV12};
    MFT_REGISTER_TYPE_INFO dst{MFMediaType_Video,mediaSubtype(p)};
    IMFActivate** list=nullptr;UINT32 count=0;
    ComPtr<IMFActivate> result;
    if(SUCCEEDED(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER,MFT_ENUM_FLAG_SYNCMFT|MFT_ENUM_FLAG_SORTANDFILTER,
                           &src,&dst,&list,&count))){
        if(count)result=list[0];
        for(UINT32 i=0;i<count;++i)list[i]->Release();
        CoTaskMemFree(list);
    }
    return result;
}

// A complete keyframe for every sample. This allows a cached black packet to
// replace any live sample without referring to earlier frames.
struct AnnexB {
    bool sps=false,pps=false,vps=false,idr=false,delta=false;
    AnnexB(const BYTE* data,DWORD length,bool hevc){
        for(DWORD i=0;i+3<length;++i){
            if(data[i] || data[i+1] || data[i+2]!=1)continue;
            if(hevc){
                int type=(data[i+3]>>1)&63;
                vps|=type==32;sps|=type==33;pps|=type==34;
                idr|=type==19 || type==20;delta|=type<32 && type!=19 && type!=20;
            } else {
                int type=data[i+3]&31;
                sps|=type==7;pps|=type==8;idr|=type==5;delta|=type>=1 && type<=4;
            }
            i+=3;
        }
    }
    bool complete(bool hevc) const {return sps && pps && (!hevc || vps);}
};

class MftEncoder final : public Encoder {
    ComPtr<IMFActivate> activation;
    Format f;
    ComPtr<IMFTransform> mft;
    ComPtr<ICodecAPI> settings;
    ComPtr<IMFSample> target;
    std::vector<BYTE> header;
    REFERENCE_TIME time=0;
    bool started=false;
    void option(const GUID& key,ULONG value){
        if(!settings)return;
        VARIANT v{};v.vt=VT_UI4;v.ulVal=value;
        settings->SetValue(&key,&v);
    }
    HRESULT makeType(IMFMediaType** result,REFGUID subtype) const {
        ComPtr<IMFMediaType> mt;
        TRY(MFCreateMediaType(&mt));
        TRY(mt->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        TRY(mt->SetGUID(MF_MT_SUBTYPE,subtype));
        TRY(MFSetAttributeSize(mt.Get(),MF_MT_FRAME_SIZE,f.w,f.h));
        TRY(MFSetAttributeRatio(mt.Get(),MF_MT_FRAME_RATE,UINT32((10000000+f.interval/2)/f.interval),1));
        TRY(MFSetAttributeRatio(mt.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1));
        TRY(mt->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
        return mt.CopyTo(result);
    }
    HRESULT put(const BYTE* y){
        const DWORD n=f.w*f.h,bytes=n*3/2;
        ComPtr<IMFSample> sample;
        ComPtr<IMFMediaBuffer> buffer;
        TRY(MFCreateSample(&sample));
        TRY(MFCreateAlignedMemoryBuffer(bytes,MF_64_BYTE_ALIGNMENT,&buffer));
        BYTE* ptr=nullptr;
        TRY(buffer->Lock(&ptr,nullptr,nullptr));
        int rc=libyuv::I420ToNV12(y,f.w,y+n,f.w/2,y+n+n/4,f.w/2,ptr,f.w,ptr+n,f.w,f.w,f.h);
        TRY(buffer->Unlock());
        if(rc)return E_FAIL;
        TRY(buffer->SetCurrentLength(bytes));
        TRY(sample->AddBuffer(buffer.Get()));
        TRY(sample->SetSampleTime(time));
        TRY(sample->SetSampleDuration(f.interval));
        option(CODECAPI_AVEncVideoForceKeyFrame,1);
        return mft->ProcessInput(0,sample.Get(),0);
    }
    DWORD copyFrame(BYTE* dest,const BYTE* data,DWORD len) const {
        if(len>f.size() || len<4)return 0;
        DWORD extra=0;
        const auto p=f.pixel->packing;
        if(p==Packing::Vp8){
            if(len<10 || (data[0]&1) || data[3]!=0x9d || data[4]!=1 || data[5]!=0x2a)return 0;
        } else if(p==Packing::Vp9){
            // Profile 0, shown keyframe with the VP9 synchronization code.
            if((data[0]&0xfe)!=0x82 || data[1]!=0x49 || data[2]!=0x83 || data[3]!=0x42)return 0;
        } else {
            bool hevc=p==Packing::Hevc;
            AnnexB nal(data,len,hevc);
            if(!nal.idr || nal.delta)return 0;
            if(!nal.complete(hevc)){
                extra=DWORD(header.size());
                if(!extra || extra>f.size()-len)return 0;
                memcpy(dest,header.data(),extra);
            }
        }
        memcpy(dest+extra,data,len);
        return extra+len;
    }
    HRESULT get(BYTE* dest,DWORD& used){
        MFT_OUTPUT_DATA_BUFFER item{};
        DWORD status=0;
        item.pSample=target.Get();
        if(target){
            ComPtr<IMFMediaBuffer> out;
            TRY(target->GetBufferByIndex(0,&out));
            TRY(out->SetCurrentLength(0));
        }
        HRESULT hr=mft->ProcessOutput(0,1,&item,&status);
        if(item.pEvents)item.pEvents->Release();
        ComPtr<IMFSample> owner;
        if(item.pSample && item.pSample!=target.Get())owner.Attach(item.pSample);
        if(FAILED(hr))return hr;
        if(!item.pSample || (item.dwStatus&MFT_OUTPUT_DATA_BUFFER_INCOMPLETE))return E_UNEXPECTED;
        LONGLONG stamp=0;
        TRY(item.pSample->GetSampleTime(&stamp));
        if(stamp!=time)return E_UNEXPECTED; // never deliver a delayed pre-lock image
        ComPtr<IMFMediaBuffer> buffer;
        TRY(item.pSample->ConvertToContiguousBuffer(&buffer));
        BYTE* data=nullptr;DWORD len=0;
        TRY(buffer->Lock(&data,nullptr,&len));
        used=copyFrame(dest,data,len);
        TRY(buffer->Unlock());
        return used?S_OK:E_UNEXPECTED;
    }
public:
    explicit MftEncoder(Format format):f(format){}
    ~MftEncoder() override {
        if(mft)mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING,0);
        target.Reset();settings.Reset();mft.Reset();
        if(activation){activation->ShutdownObject();activation.Reset();}
        if(started)MFShutdown();
    }
    HRESULT init(){
        TRY(MFStartup(MF_VERSION,MFSTARTUP_LITE));started=true;
        const auto p=f.pixel->packing;
        activation=findEncoder(p);
        if(!activation)return MF_E_TOPO_CODEC_NOT_FOUND;
        TRY(activation->ActivateObject(IID_PPV_ARGS(&mft)));
        ComPtr<IMFAttributes> attributes;
        if(SUCCEEDED(mft->GetAttributes(&attributes)))attributes->SetUINT32(MF_LOW_LATENCY,TRUE);
        if(SUCCEEDED(mft.As(&settings))){
            VARIANT on{};on.vt=VT_BOOL;on.boolVal=VARIANT_TRUE;
            settings->SetValue(&CODECAPI_AVLowLatencyMode,&on);
            option(CODECAPI_AVEncMPVDefaultBPictureCount,0);
            option(CODECAPI_AVEncMPVGOPSize,1);
        }
        ComPtr<IMFMediaType> in,out,active;
        TRY(makeType(&out,mediaSubtype(p)));
        TRY(out->SetUINT32(MF_MT_AVG_BITRATE,f.bitRate()));
        if(p==Packing::Avc)TRY(out->SetUINT32(MF_MT_MPEG2_PROFILE,eAVEncH264VProfile_Base));
        if(p==Packing::Hevc)TRY(out->SetUINT32(MF_MT_MPEG2_PROFILE,eAVEncH265VProfile_Main_420_8));
        TRY(mft->SetOutputType(0,out.Get(),0));
        TRY(makeType(&in,MFVideoFormat_NV12));
        TRY(in->SetUINT32(MF_MT_DEFAULT_STRIDE,f.w));
        TRY(mft->SetInputType(0,in.Get(),0));
        TRY(mft->GetOutputCurrentType(0,&active));
        UINT32 len=0;
        if(SUCCEEDED(active->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER,&len)) && len && len<=65536){
            header.resize(len);
            TRY(active->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER,header.data(),len,nullptr));
            AnnexB nal(header.data(),len,p==Packing::Hevc);
            if(!nal.complete(p==Packing::Hevc) || nal.idr || nal.delta)header.clear();
        }
        MFT_OUTPUT_STREAM_INFO info{};
        TRY(mft->GetOutputStreamInfo(0,&info));
        if(!(info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)){
            ComPtr<IMFMediaBuffer> buf;
            TRY(MFCreateSample(&target));
            TRY(MFCreateAlignedMemoryBuffer(std::max(info.cbSize,f.size()),MF_64_BYTE_ALIGNMENT,&buf));
            TRY(target->AddBuffer(buf.Get()));
        }
        TRY(mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0));
        return mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);
    }
    DWORD write(BYTE* dest,const BYTE* i420) override {
        DWORD used=0;
        HRESULT hr=put(i420);
        if(SUCCEEDED(hr))hr=get(dest,used);
        // A timestamp cannot be reused after a dropped/deferred output. Flush
        // anything queued so a retry cannot expose an image from before a lock.
        time+=f.interval;
        if(FAILED(hr)){
            mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH,0);
            mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);
            return 0;
        }
        return used;
    }
};
#undef TRY
}

bool encoderInstalled(Packing p){
    static const auto installed=[](){
        std::array<bool,4> found{};
        if(SUCCEEDED(MFStartup(MF_VERSION,MFSTARTUP_LITE))){
            for(auto codec:{Packing::Avc,Packing::Hevc,Packing::Vp8,Packing::Vp9})
                found[int(codec)-int(Packing::Avc)]=findEncoder(codec)!=nullptr;
            MFShutdown();
        }
        return found;
    }();
    return p>=Packing::Avc && p<=Packing::Vp9 && installed[int(p)-int(Packing::Avc)];
}

std::unique_ptr<Encoder> createEncoder(const Format& f){
    if(f.pixel->packing==Packing::Jpeg){
        auto codec=std::make_unique<Jpeg>(f);
        if(SUCCEEDED(codec->init()))return codec;
    } else if(f.pixel->usesMft()){
        auto codec=std::make_unique<MftEncoder>(f);
        if(SUCCEEDED(codec->init()))return codec;
    }
    return {};
}
}
