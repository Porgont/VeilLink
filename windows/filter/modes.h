#pragma once
#include "bus.h"
#include <dshow.h>
#include <dvdmedia.h>
#include <vector>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace veil {
// The media subtype and the packed pixel representation are separate. Aliases
// keep the GUID requested by the downstream filter throughout negotiation.
enum class Packing {
    Bgr24, Bgr32, Rgb565, Rgb555, Argb1555, Argb4444, Ar30, Ab30,
    Index8, Index4, Mono1,
    Yuy2, Uyvy, Yvyu, Vyuy, I420, Yv12, Nv12, Nv21, Nv16, Nv61, Nv24, Nv42, Nv11,
    I422, Yv16, I444, Yv24, Ayuv, Gray8, Gray16, Y411, Y41p, Yvu9, Y211,
    Hdyc, Y41t, Y42t, V210, V216, V308, V408, V410, P41x,
    P01x, P21x, Y21x, Y410, Y416, Jpeg, Avc, Hevc, Vp8, Vp9
};
bool encoderInstalled(Packing p);
constexpr GUID videoCode(const char (&tag)[5]){
    return {MAKEFOURCC(tag[0],tag[1],tag[2],tag[3]),0,0x10,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
}
struct PixelSpec {
    const char* name;
    GUID id;
    Packing packing;
    int bits;
    bool rgb() const {return packing<=Packing::Mono1;}
    bool usesMft() const {return packing>=Packing::Avc;}
    bool compressed() const {return packing==Packing::Jpeg || usesMft();}
    bool installed() const {return !usesMft() || encoderInstalled(packing);}
    DWORD compression() const {
        if(!rgb())return id.Data1;
        return packing==Packing::Rgb565 ? BI_BITFIELDS : BI_RGB;
    }
    unsigned palette() const {return rgb() && bits<=8 ? 1u<<bits : 0;}
    DWORD extraBytes() const {return packing==Packing::Rgb565 ? 12u : palette()*4;}
    bool supports(int w,int h) const {
        if(!dimensions(w,h))return false;
        switch(packing){
        case Packing::Nv11:case Packing::Y411:case Packing::Y211:return w%4==0;
        case Packing::Y41p:case Packing::Y41t:return w%8==0;
        case Packing::Yvu9:return w%4==0 && h%4==0;
        case Packing::Avc:case Packing::Hevc:case Packing::Vp8:case Packing::Vp9:
            return w>=64 && h>=64 && w<=3840 && h<=3840 && w*h<=3840*2160;
        default:return true;
        }
    }
};
inline const PixelSpec pixelTypes[]={
    // Preserve the existing order for clients that only consider the first few modes.
    {"RGB24",MEDIASUBTYPE_RGB24,Packing::Bgr24,24},
    {"YUY2",MEDIASUBTYPE_YUY2,Packing::Yuy2,16},
    {"NV12",MEDIASUBTYPE_NV12,Packing::Nv12,12},
    {"RGB32",MEDIASUBTYPE_RGB32,Packing::Bgr32,32},
    {"ARGB32",MEDIASUBTYPE_ARGB32,Packing::Bgr32,32},
    {"UYVY",MEDIASUBTYPE_UYVY,Packing::Uyvy,16},
    {"I420",videoCode("I420"),Packing::I420,12},
    {"IYUV",MEDIASUBTYPE_IYUV,Packing::I420,12},
    {"YV12",MEDIASUBTYPE_YV12,Packing::Yv12,12},
    {"NV21",videoCode("NV21"),Packing::Nv21,12},
    {"MJPG",MEDIASUBTYPE_MJPG,Packing::Jpeg,24},
    {"YUYV",MEDIASUBTYPE_YUYV,Packing::Yuy2,16},
    {"YVYU",MEDIASUBTYPE_YVYU,Packing::Yvyu,16},
    {"VYUY",videoCode("VYUY"),Packing::Vyuy,16},
    {"NV16",videoCode("NV16"),Packing::Nv16,16},
    {"NV61",videoCode("NV61"),Packing::Nv61,16},
    {"NV24",videoCode("NV24"),Packing::Nv24,24},
    {"NV42",videoCode("NV42"),Packing::Nv42,24},
    {"NV11",MEDIASUBTYPE_NV11,Packing::Nv11,12},
    {"I422",videoCode("I422"),Packing::I422,16},
    {"YV16",videoCode("YV16"),Packing::Yv16,16},
    {"I444",videoCode("I444"),Packing::I444,24},
    {"YV24",videoCode("YV24"),Packing::Yv24,24},
    {"AYUV",MEDIASUBTYPE_AYUV,Packing::Ayuv,32},
    {"Y800",videoCode("Y800"),Packing::Gray8,8},
    {"GREY",videoCode("GREY"),Packing::Gray8,8},
    {"Y8",videoCode("Y8  "),Packing::Gray8,8},
    {"Y16",videoCode("Y16 "),Packing::Gray16,16},
    {"RGB565",MEDIASUBTYPE_RGB565,Packing::Rgb565,16},
    {"RGB555",MEDIASUBTYPE_RGB555,Packing::Rgb555,16},
    {"ARGB1555",MEDIASUBTYPE_ARGB1555,Packing::Argb1555,16},
    {"ARGB4444",MEDIASUBTYPE_ARGB4444,Packing::Argb4444,16},
    {"A2R10G10B10",MEDIASUBTYPE_A2R10G10B10,Packing::Ar30,32},
    {"A2B10G10R10",MEDIASUBTYPE_A2B10G10R10,Packing::Ab30,32},
    {"RGB8",MEDIASUBTYPE_RGB8,Packing::Index8,8},
    {"RGB4",MEDIASUBTYPE_RGB4,Packing::Index4,4},
    {"RGB1",MEDIASUBTYPE_RGB1,Packing::Mono1,1},
    {"Y411",MEDIASUBTYPE_Y411,Packing::Y411,12},
    {"Y41P",MEDIASUBTYPE_Y41P,Packing::Y41p,12},
    {"YVU9",MEDIASUBTYPE_YVU9,Packing::Yvu9,9},
    {"Y211",MEDIASUBTYPE_Y211,Packing::Y211,8},
    {"P010",MEDIASUBTYPE_P010,Packing::P01x,24},
    {"P016",MEDIASUBTYPE_P016,Packing::P01x,24},
    {"P210",videoCode("P210"),Packing::P21x,32},
    {"P216",videoCode("P216"),Packing::P21x,32},
    {"Y210",MEDIASUBTYPE_Y210,Packing::Y21x,32},
    {"Y216",MEDIASUBTYPE_Y216,Packing::Y21x,32},
    {"Y410",videoCode("Y410"),Packing::Y410,32},
    {"Y416",videoCode("Y416"),Packing::Y416,64},
    {"HDYC",videoCode("HDYC"),Packing::Hdyc,16},
    {"Y41T",videoCode("Y41T"),Packing::Y41t,12},
    {"Y42T",videoCode("Y42T"),Packing::Y42t,16},
    {"v210",videoCode("v210"),Packing::V210,20},
    {"v216",videoCode("v216"),Packing::V216,32},
    {"v308",videoCode("v308"),Packing::V308,24},
    {"v408",videoCode("v408"),Packing::V408,32},
    {"v410",videoCode("v410"),Packing::V410,32},
    {"P410",videoCode("P410"),Packing::P41x,48},
    {"P416",videoCode("P416"),Packing::P41x,48},
    {"H264",MEDIASUBTYPE_H264,Packing::Avc,24},
    {"HEVC",videoCode("HEVC"),Packing::Hevc,24},
    {"VP80",videoCode("VP80"),Packing::Vp8,24},
    {"VP90",videoCode("VP90"),Packing::Vp9,24}
};
// Additional names recognized for explicit requests without duplicating the
// complete resolution list for the same packing.
inline const PixelSpec aliases[]={
    {"YU12",videoCode("YU12"),Packing::I420,12},
    {"I400",videoCode("I400"),Packing::Gray8,8},
    {"Y42B",videoCode("Y42B"),Packing::I422,16},
    {"Y444",videoCode("Y444"),Packing::I444,24},
    {"YUNV",videoCode("YUNV"),Packing::Yuy2,16},
    {"UYNV",videoCode("UYNV"),Packing::Uyvy,16},
    {"Y422",videoCode("Y422"),Packing::Uyvy,16},
    {"2vuy",videoCode("2vuy"),Packing::Uyvy,16},
    {"h264",videoCode("h264"),Packing::Avc,24},
    {"x264",videoCode("x264"),Packing::Avc,24},
    {"X264",videoCode("X264"),Packing::Avc,24},
    {"H265",videoCode("H265"),Packing::Hevc,24},
    {"h265",videoCode("h265"),Packing::Hevc,24},
    {"hevc",videoCode("hevc"),Packing::Hevc,24}
};
inline const PixelSpec* findPixel(REFGUID id){
    for(const auto& s:pixelTypes)if(s.id==id)return &s;
    for(const auto& s:aliases)if(s.id==id)return &s;
    return nullptr;
}
inline RGBQUAD paletteColor(unsigned i,int bits) {
    // Match the indexed output in pixels.cpp. All palettes start with black.
    if(bits==1){auto c=BYTE(i?255:0);return {c,c,c,0};}
    if(bits==4)return {BYTE((i&1)*255),BYTE(((i>>1)&3)*85),BYTE((i>>3)*255),0};
    return {BYTE((i&3)*85),BYTE(((i>>2)&7)*255/7),BYTE((i>>5)*255/7),0};
}
inline constexpr DWORD masks565[]={0xf800,0x07e0,0x001f};

struct Format {
    int w=1280,h=720;
    REFERENCE_TIME interval=333333;
    const PixelSpec* pixel=&pixelTypes[0];
    bool info2=false, topDown=false;
    bool compact=false;
    // Some capture clients use the storage-plane count for planar video.
    WORD planes() const {
        if(!compact)return 1;
        return pixel->packing==Packing::Nv12?2:pixel->packing==Packing::I420?3:1;
    }
    void describe(VIDEO_STREAM_CONFIG_CAPS& c) const {
        c={};c.guid=headerType();
        c.InputSize=c.MinCroppingSize=c.MaxCroppingSize=c.MinOutputSize=c.MaxOutputSize={w,h};
        c.CropGranularityX=w;c.CropGranularityY=h;
        c.MinFrameInterval=c.MaxFrameInterval=interval;
        c.MinBitsPerSecond=c.MaxBitsPerSecond=(LONG)std::min<DWORD>(LONG_MAX,bitRate());
    }

    GUID subtype() const {return pixel->id;}
    GUID headerType() const {return info2?FORMAT_VideoInfo2:FORMAT_VideoInfo;}
    DWORD stride() const {
        if(pixel->packing==Packing::V210)return ((w+47)/48)*128;
        return ((w*pixel->bits+31)/32)*4; // RGB DIB row
    }
    DWORD size() const {
        if(pixel->rgb() || pixel->packing==Packing::V210)return stride()*h;
        if(pixel->compressed())return w*h*3+65536; // allocator capacity, not sample length
        return w*h*pixel->bits/8;
    }
    REFERENCE_TIME fastest() const {return pixel->usesMft()?166666:20833;}
    DWORD bitRate() const {
        if(pixel->usesMft())
            return DWORD(std::clamp<LONGLONG>(w*h*5000000LL/interval,750000,60000000));
        return DWORD(std::min<LONGLONG>(UINT32_MAX,size()*80000000LL/interval));
    }
    HRESULT make(AM_MEDIA_TYPE* mt) const {
        if(!mt)return E_POINTER;
        *mt={};
        DWORD base=info2?sizeof(VIDEOINFOHEADER2):sizeof(VIDEOINFOHEADER);
        DWORD len=base+pixel->extraBytes();
        BYTE* data=static_cast<BYTE*>(CoTaskMemAlloc(len));
        if(!data)return E_OUTOFMEMORY;
        memset(data,0,len);
        mt->majortype=MEDIATYPE_Video; mt->subtype=subtype();
        mt->formattype=headerType(); mt->pbFormat=data; mt->cbFormat=len;
        mt->bFixedSizeSamples=!pixel->compressed();
        mt->lSampleSize=pixel->compressed()?0:size();
        BITMAPINFOHEADER* header;
        if(info2){
            auto& v=*reinterpret_cast<VIDEOINFOHEADER2*>(data);
            v.AvgTimePerFrame=interval; v.dwBitRate=bitRate();
            if(compact)v.rcSource=v.rcTarget={0,0,w,h};
            v.dwPictAspectRatioX=w; v.dwPictAspectRatioY=h;
            header=&v.bmiHeader;
        } else {
            auto& v=*reinterpret_cast<VIDEOINFOHEADER*>(data);
            v.AvgTimePerFrame=interval; v.dwBitRate=bitRate();
            if(compact)v.rcSource=v.rcTarget={0,0,w,h};
            header=&v.bmiHeader;
        }
        auto& b=*header;
        b.biSize=sizeof(b); b.biWidth=w; b.biHeight=topDown?-h:h; b.biPlanes=planes();
        b.biBitCount=WORD(pixel->bits); b.biCompression=pixel->compression();
        b.biSizeImage=size(); b.biClrUsed=pixel->palette();
        if(pixel->packing==Packing::Rgb565)memcpy(data+base,masks565,sizeof(masks565));
        for(unsigned i=0;i<b.biClrUsed;++i)
            reinterpret_cast<RGBQUAD*>(data+base)[i]=paletteColor(i,pixel->bits);
        return S_OK;
    }
    HRESULT allocate(AM_MEDIA_TYPE** p) const {
        if(!p)return E_POINTER;
        *p=static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
        if(!*p)return E_OUTOFMEMORY;
        auto hr=make(*p);
        if(FAILED(hr)){CoTaskMemFree(*p); *p=nullptr;}
        return hr;
    }
    enum class Context { Connection, Configuration };
    bool parse(const AM_MEDIA_TYPE* mt,Context context=Context::Connection) {
        if(!mt || mt->majortype!=MEDIATYPE_Video || !mt->pbFormat || mt->cbFormat>4096)return false;
        auto spec=findPixel(mt->subtype);
        if(!spec || !spec->installed())return false;
        info2=mt->formattype==FORMAT_VideoInfo2;
        DWORD base=info2?sizeof(VIDEOINFOHEADER2):sizeof(VIDEOINFOHEADER);
        if((!info2 && mt->formattype!=FORMAT_VideoInfo) || mt->cbFormat<base)return false;
        const BITMAPINFOHEADER* header;
        if(info2){
            const auto& v=*reinterpret_cast<const VIDEOINFOHEADER2*>(mt->pbFormat);
            interval=v.AvgTimePerFrame; header=&v.bmiHeader;
        } else {
            const auto& v=*reinterpret_cast<const VIDEOINFOHEADER*>(mt->pbFormat);
            interval=v.AvgTimePerFrame; header=&v.bmiHeader;
        }
        const auto& b=*header;
        // A capture client can keep the NV12 or I420 header when asking
        // SetFormat for YUY2. Validate those extra planes against the
        // *original* packing. Only canonical headers can connect.
        bool planar=(b.biPlanes==2 && b.biCompression==MEDIASUBTYPE_NV12.Data1) ||
                    (b.biPlanes==3 && b.biCompression==videoCode("I420").Data1);
        if((b.biPlanes!=1 && !(planar && b.biBitCount==12)) || b.biHeight==LONG_MIN || b.biSize<sizeof(b) ||
           b.biSize>mt->cbFormat-base+sizeof(b))return false;
        w=b.biWidth; h=b.biHeight<0?-b.biHeight:b.biHeight;
        pixel=spec; topDown=pixel->rgb() && b.biHeight<0;
        compact=planar;
        if(!interval)interval=333333;
        if(!pixel->supports(w,h) || interval<fastest() || interval>10000000)return false;
        // Unity modifies only subtype, dimensions and interval. SetFormat selects
        // a mode. GetFormat rebuilds the derived fields before pin negotiation.
        if(context==Context::Configuration)return true;
        if(b.biCompression!=pixel->compression() || (b.biHeight<0 && pixel->compressed()))return false;
        if(pixel->compressed())return !mt->bFixedSizeSamples && (b.biBitCount==0 || b.biBitCount==pixel->bits);
        if(b.biBitCount!=pixel->bits || (b.biSizeImage && b.biSizeImage!=size()) ||
           (mt->lSampleSize && mt->lSampleSize<size()))return false;
        if(pixel->extraBytes()){
            if(b.biSize!=sizeof(b) || mt->cbFormat<base+pixel->extraBytes())return false;
            const BYTE* extra=mt->pbFormat+base;
            if(pixel->packing==Packing::Rgb565)return memcmp(extra,masks565,sizeof(masks565))==0;
            if(b.biClrUsed && b.biClrUsed!=pixel->palette())return false;
            for(unsigned i=0;i<pixel->palette();++i){
                auto color=paletteColor(i,pixel->bits);
                if(memcmp(extra+4*i,&color,3))return false;
            }
        }
        return true;
    }
};

// Offer desktop selfie tracking one compact 4:3 profile, with the same
// uncompressed choices as an OBS virtual camera. Other clients use available().
inline Format selfieDefault(){
    return {640,480,500000,&pixelTypes[2],false,false,true};
}
inline std::vector<Format> selfieModes(const Format& first){
    std::vector<Format> formats{first};
    for(const auto* spec:{&pixelTypes[2],&pixelTypes[6],&pixelTypes[1]}){
        if(spec==first.pixel)continue;
        formats.push_back({first.w,first.h,first.interval,spec,false,false,true});
    }
    return formats;
}

inline std::vector<Format> available(const Format& first){
    static constexpr int modes[][2]={{1280,720},{640,480},{1920,1080},{720,1280},{1080,1920},{640,360},
        {960,540},{854,480},{1280,960},{2560,1440},{3840,2160},{800,600},{320,240},{176,144},{480,640}};
    std::vector<Format> formats;
    formats.reserve((std::size(modes)+1)*std::size(pixelTypes)+1);
    formats.push_back(first);
    auto append=[&](int w,int h,const PixelSpec& p){
        if(!p.supports(w,h) || !p.installed())return;
        if(first.w==w && first.h==h && first.pixel==&p)return;
        formats.push_back({w,h,333333,&p});
    };
    // Keep legacy capture modes first and add phone-native sizes, including portrait.
    for(size_t start:{size_t(0),size_t(3)}){
        const size_t stop=start?std::size(pixelTypes):3;
        bool native=false;
        for(auto& res:modes){
            native|=res[0]==first.w && res[1]==first.h;
            for(size_t i=start;i<stop;++i)append(res[0],res[1],pixelTypes[i]);
        }
        if(!native)for(size_t i=start;i<stop;++i)append(first.w,first.h,pixelTypes[i]);
    }
    if(first.pixel!=&pixelTypes[0]){
        // Move a requested preference ahead of fallbacks for every resolution.
        std::stable_partition(formats.begin()+1,formats.end(),
            [&](const Format& f){return f.pixel==first.pixel;});
    }
    return formats;
}
}
