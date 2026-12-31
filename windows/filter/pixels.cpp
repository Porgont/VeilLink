#include "pixels.h"
#include <libyuv.h>

namespace veil {
using P=Packing;
namespace {
inline BYTE gray(BYTE value){
    return BYTE(std::clamp(((int(value)-16)*255+109)/219,0,255));
}
inline BYTE average(BYTE a,BYTE b){return BYTE((a+b+1)/2);}
inline uint16_t wide(BYTE x){return uint16_t(x)<<8;}

// v210 uses four little-endian words per six pixels. Rows end at a 128-byte
// boundary. All unused fields, including the partial final group, must be zero.
void v210(BYTE* dest,const Format& f,const BYTE* src){
    const int n=f.w*f.h;
    const auto pack=[](unsigned a,unsigned b,unsigned c){return (a<<2)|(b<<12)|(c<<22);};
    for(int row=0;row<f.h;++row,dest+=f.stride()){
        if(!src && row){memcpy(dest,dest-f.stride(),f.stride());continue;}
        auto out=reinterpret_cast<uint32_t*>(dest);
        const int c0=(row/2)*(f.w/2);
        for(int x=0;x<f.w;x+=6){
            auto l=[&](int i){return x+i>=f.w?0:src?src[row*f.w+x+i]:16;};
            auto u=[&](int i){return x+2*i>=f.w?0:src?src[n+c0+x/2+i]:128;};
            auto v=[&](int i){return x+2*i>=f.w?0:src?src[n+n/4+c0+x/2+i]:128;};
            *out++=pack(u(0),l(0),v(0));*out++=pack(l(1),u(1),l(2));
            *out++=pack(v(1),l(3),u(2));*out++=pack(l(4),v(2),l(5));
        }
        std::fill(out,reinterpret_cast<uint32_t*>(dest+f.stride()),0u);
    }
}
}

PixelWriter::PixelWriter(const Format& format):f(format){
    if(!f.pixel->compressed())return;
    encoder=createEncoder(f);
    if(!encoder)return;
    // Cache a complete, independently decodable black frame before any live
    // input. An active stream can go black even after an encoder failure.
    int n=f.w*f.h;
    std::vector<BYTE> blank(n*3/2,128), packet(f.size());
    memset(blank.data(),16,n);
    DWORD used=encoder->write(packet.data(),blank.data());
    if(used && used<=f.size())blackPacket.assign(packet.data(),packet.data()+used);
}

void PixelWriter::clearTail(BYTE* dest,DWORD length) const {
    // DirectShow recycles buffers. Do not leave part of an earlier frame
    // accessible past the end of a smaller JPEG or AVC packet.
    memset(dest+length,0,f.size()-length);
}

DWORD PixelWriter::write(BYTE* dest,const BYTE* i420){
    if(!f.pixel->compressed())return raw(dest,i420);
    if(!ready())return 0;
    DWORD bytes=encoder->write(dest,i420);
    if(!bytes || bytes>f.size())return black(dest);
    clearTail(dest,bytes);
    return bytes;
}

DWORD PixelWriter::black(BYTE* dest) const {
    const int n=f.w*f.h;
    const DWORD len=f.size();
    auto fill16=[&](uint16_t value){std::fill_n(reinterpret_cast<uint16_t*>(dest),len/2,value);};
    auto fill32=[&](uint32_t value){std::fill_n(reinterpret_cast<uint32_t*>(dest),len/4,value);};
    switch(f.pixel->packing){
    case P::Jpeg:case P::Avc:case P::Hevc:case P::Vp8:case P::Vp9:
        if(!ready()){memset(dest,0,len);return 0;}
        memcpy(dest,blackPacket.data(),blackPacket.size());
        clearTail(dest,DWORD(blackPacket.size()));
        return DWORD(blackPacket.size());
    case P::Bgr32:fill32(0xff000000u);break;
    case P::Ar30:case P::Ab30:fill32(0xc0000000u);break;
    case P::Argb1555:fill16(0x8000);break;
    case P::Argb4444:fill16(0xf000);break;
    case P::Bgr24:case P::Rgb555:case P::Rgb565:
    case P::Index8:case P::Index4:case P::Mono1:case P::Gray8:case P::Gray16:
        memset(dest,0,len);break;
    case P::Yuy2:case P::Yvyu:case P::Y211:fill16(0x8010);break;
    case P::Uyvy:case P::Vyuy:case P::Hdyc:fill16(0x1080);break;
    case P::Y42t:fill16(0x1180);break;
    case P::V210:v210(dest,f,nullptr);break;
    case P::V216:fill32(0x10008000u);break;
    case P::V308:
        for(int i=0;i<n;++i){*dest++=128;*dest++=16;*dest++=128;}
        break;
    case P::V408:fill32(0xeb801080u);break;
    case P::V410:fill32(0x80040800u);break;
    case P::Ayuv:fill32(0xff108080u);break;
    case P::Y411:
        for(DWORD i=0;i<len;i+=3){dest[i]=128;dest[i+1]=dest[i+2]=16;}
        break;
    case P::Y41p:case P::Y41t:
        for(DWORD i=0;i<len;i+=12){
            memset(dest+i,f.pixel->packing==P::Y41t?17:16,12);
            dest[i]=dest[i+2]=dest[i+4]=dest[i+6]=128;
        }
        break;
    case P::P01x:case P::P21x:case P::P41x:{
        auto out=reinterpret_cast<uint16_t*>(dest);
        std::fill_n(out,n,uint16_t(0x1000));std::fill_n(out+n,len/2-n,uint16_t(0x8000));
        break;
    }
    case P::Y21x:fill32(0x80001000u);break;
    case P::Y410:fill32(0xe0010200u);break;
    case P::Y416:{
        auto out=reinterpret_cast<uint16_t*>(dest);
        for(int i=0;i<n;++i){*out++=0x8000;*out++=0x1000;*out++=0x8000;*out++=0xffff;}
        break;
    }
    default: // planar/semi-planar YUV, with a tightly packed 8-bit luma plane
        memset(dest,16,n);memset(dest+n,128,len-n);break;
    }
    return len;
}

DWORD PixelWriter::packedRgb(BYTE* dest,const BYTE* y){
    const auto p=f.pixel->packing;
    const int w=f.w,h=f.h,n=w*h,pitch=f.stride();
    const BYTE* u=y+n;const BYTE* v=u+n/4;
    memset(dest,0,f.size());
    // Convert one pair of lines at a time so these legacy modes require
    // a small line buffer instead of another full-resolution RGB image.
    if(p!=P::Mono1)scratch.resize(w*6);
    for(int row=0;row<h;++row){
        BYTE* line=dest+pitch*(f.topDown?row:h-1-row);
        if(p==P::Mono1){
            for(int x=0;x<w;++x)if(y[row*w+x]>=126)line[x/8]|=BYTE(0x80>>(x%8));
            continue;
        }
        if(!(row&1) && libyuv::I420ToRGB24(y+row*w,w,u+row*w/4,w/2,v+row*w/4,w/2,
           scratch.data(),w*3,w,2))return 0;
        auto* src=scratch.data()+(row&1)*w*3;
        for(int x=0;x<w;++x,src+=3){
            const int b=src[0],g=src[1],r=src[2];
            switch(p){
            case P::Rgb555:case P::Argb1555:
                reinterpret_cast<uint16_t*>(line)[x]=uint16_t((p==P::Argb1555?0x8000:0)|
                    ((r>>3)<<10)|((g>>3)<<5)|(b>>3));break;
            case P::Argb4444:
                reinterpret_cast<uint16_t*>(line)[x]=uint16_t(0xf000|((r>>4)<<8)|((g>>4)<<4)|(b>>4));break;
            case P::Index8:line[x]=BYTE((r&0xe0)|((g>>3)&0x1c)|(b>>6));break;
            case P::Index4:{
                BYTE index=BYTE(((r>>7)<<3)|((g>>6)<<1)|(b>>7));
                line[x/2]|=BYTE(index<<((x&1)?0:4));break;
            }
            default:return 0;
            }
        }
    }
    return f.size();
}

DWORD PixelWriter::legacy(BYTE* dest,const BYTE* y){
    const auto p=f.pixel->packing;
    const int w=f.w,h=f.h,n=w*h;
    const BYTE* u=y+n;const BYTE* v=u+n/4;
    if(p==P::Yvu9){
        memcpy(dest,y,n);
        for(int plane=0;plane<2;++plane){
            const BYTE* src=plane?u:v;
            auto out=dest+n+plane*n/16;
            for(int row=0;row<h/2;row+=2){
                for(int x=0;x<w/2;x+=2){
                    const auto s=src+row*(w/2)+x;
                    *out++=BYTE((s[0]+s[1]+s[w/2]+s[w/2+1]+2)/4);
                }
            }
        }
        return f.size();
    }
    if(p==P::Nv11){memcpy(dest,y,n);dest+=n;}
    for(int row=0;row<h;++row){
        for(int x=0;x<w;x+=4){
            const BYTE* l=y+row*w+x;
            int c=(row/2)*(w/2)+x/2;
            BYTE a=average(u[c],u[c+1]),b=average(v[c],v[c+1]);
            switch(p){
            case P::Nv11:*dest++=a;*dest++=b;break;
            case P::Y211:*dest++=l[0];*dest++=a;*dest++=l[2];*dest++=b;break;
            case P::Y411:
                *dest++=a;*dest++=l[0];*dest++=l[1];*dest++=b;*dest++=l[2];*dest++=l[3];break;
            case P::Y41p:case P::Y41t:{
                auto start=dest;
                *dest++=a;*dest++=l[0];*dest++=b;*dest++=l[1];
                *dest++=average(u[c+2],u[c+3]);*dest++=l[2];
                *dest++=average(v[c+2],v[c+3]);*dest++=l[3];
                memcpy(dest,l+4,4);dest+=4;x+=4;
                if(p==P::Y41t)for(int i:{1,3,5,7,8,9,10,11})start[i]|=1;
                break;
            }
            default:return 0;
            }
        }
    }
    return f.size();
}

DWORD PixelWriter::raw(BYTE* dest,const BYTE* y){
    const int w=f.w,h=f.h,n=w*h;
    const BYTE* u=y+n;const BYTE* v=u+n/4;
    const auto p=f.pixel->packing;
    // DirectShow RGB is a bottom-up DIB unless a negative height is requested.
    // FOURCC video buffers are always top-down.
    const int rh=f.topDown?h:-h;
    int rc=0;
    switch(p){
    case P::Bgr24:
        if(int(f.stride())!=w*3)
            for(int i=0;i<h;++i)memset(dest+i*f.stride()+w*3,0,f.stride()-w*3);
        rc=libyuv::I420ToRGB24(y,w,u,w/2,v,w/2,dest,f.stride(),w,rh);break;
    case P::Bgr32:rc=libyuv::I420ToARGB(y,w,u,w/2,v,w/2,dest,4*w,w,rh);break;
    case P::Rgb565:rc=libyuv::I420ToRGB565(y,w,u,w/2,v,w/2,dest,2*w,w,rh);break;
    case P::Ar30:rc=libyuv::I420ToAR30(y,w,u,w/2,v,w/2,dest,4*w,w,rh);break;
    case P::Ab30:rc=libyuv::I420ToAB30(y,w,u,w/2,v,w/2,dest,4*w,w,rh);break;
    case P::Rgb555:case P::Argb1555:case P::Argb4444:
    case P::Index8:case P::Index4:case P::Mono1:return packedRgb(dest,y);
    case P::Yuy2:case P::Yvyu:
        if(p==P::Yvyu)std::swap(u,v);
        rc=libyuv::I420ToYUY2(y,w,u,w/2,v,w/2,dest,w*2,w,h);break;
    case P::Hdyc:{
        // HDYC packs like UYVY but expects studio-range BT.709. Convert pairs
        // of scanlines through RGB instead of relabeling the BT.601 samples.
        scratch.resize(12*w);
        auto argb=scratch.data(),luma=argb+8*w,a=luma+2*w,b=a+w;
        for(int row=0;row<h;row+=2){
            if(libyuv::I420ToARGB(y+row*w,w,u+row*w/4,w/2,v+row*w/4,w/2,argb,w*4,w,2) ||
               libyuv::ARGBToI422Matrix(argb,w*4,luma,w,a,w/2,b,w/2,&libyuv::kArgbH709Constants,w,2) ||
               libyuv::I422ToUYVY(luma,w,a,w/2,b,w/2,dest+2*row*w,w*2,w,2))return 0;
        }
        break;
    }
    case P::Uyvy:case P::Vyuy:case P::Y42t:
        if(p==P::Vyuy)std::swap(u,v);
        rc=libyuv::I420ToUYVY(y,w,u,w/2,v,w/2,dest,w*2,w,h);
        if(!rc && p==P::Y42t)for(int i=1;i<2*n;i+=2)dest[i]|=1;
        break;
    case P::I420:memcpy(dest,y,n*3/2);break;
    case P::Yv12:memcpy(dest,y,n);memcpy(dest+n,v,n/4);memcpy(dest+n+n/4,u,n/4);break;
    case P::Nv12:case P::Nv21:
        if(p==P::Nv21)std::swap(u,v);
        rc=libyuv::I420ToNV12(y,w,u,w/2,v,w/2,dest,w,dest+n,w,w,h);break;
    case P::I422:case P::Yv16:
        if(p==P::Yv16)std::swap(u,v);
        rc=libyuv::I420ToI422(y,w,u,w/2,v,w/2,dest,w,dest+n,w/2,dest+n+n/2,w/2,w,h);break;
    case P::I444:case P::Yv24:
        if(p==P::Yv24)std::swap(u,v);
        rc=libyuv::I420ToI444(y,w,u,w/2,v,w/2,dest,w,dest+n,w,dest+n*2,w,w,h);break;
    case P::Nv16:case P::Nv61:case P::Nv24:case P::Nv42:{
        memcpy(dest,y,n);
        if(p==P::Nv61 || p==P::Nv42)std::swap(u,v);
        bool full=p==P::Nv24 || p==P::Nv42;
        const int pitch=full?2*w:w;
        for(int row=0;row<h;row+=2){
            auto out=dest+n+row*pitch;
            int c=row*w/4;
            if(full){
                for(int x=0;x<w/2;++x){
                    out[4*x]=out[4*x+2]=u[c+x];out[4*x+1]=out[4*x+3]=v[c+x];
                }
            } else libyuv::MergeUVPlane(u+c,w/2,v+c,w/2,out,w,w/2,1);
            memcpy(out+pitch,out,pitch);
        }
        break;
    }
    case P::Gray8:for(int i=0;i<n;++i)dest[i]=gray(y[i]);break;
    case P::Gray16:{
        auto out=reinterpret_cast<uint16_t*>(dest);
        for(int i=0;i<n;++i)out[i]=uint16_t(gray(y[i])*257);
        break;
    }
    case P::Nv11:case P::Y411:case P::Y41p:case P::Y41t:case P::Yvu9:case P::Y211:return legacy(dest,y);
    // The phone delivers 8-bit studio range. Place those bits in the high
    // portion of the wider samples without synthesizing HDR or extra precision.
    case P::P01x:case P::P21x:case P::P41x:{
        auto out=reinterpret_cast<uint16_t*>(dest);
        for(int i=0;i<n;++i)*out++=wide(y[i]);
        const bool repeat=p!=P::P01x;
        const int pitch=p==P::P41x?w*2:w;
        for(int row=0;row<h/2;++row){
            for(int i=row*w/2;i<(row+1)*w/2;++i){
                *out++=wide(u[i]);*out++=wide(v[i]);
                if(p==P::P41x){*out++=wide(u[i]);*out++=wide(v[i]);}
            }
            if(repeat){memcpy(out,out-pitch,pitch*2);out+=pitch;}
        }
        break;
    }
    case P::V210:v210(dest,f,y);break;
    case P::V216:case P::Y21x:{
        auto out=reinterpret_cast<uint16_t*>(dest);
        for(int row=0;row<h;++row)for(int x=0;x<w;x+=2){
            int i=row*w+x,c=(row/2)*(w/2)+x/2;
            if(p==P::V216){
                *out++=wide(u[c]);*out++=wide(y[i]);*out++=wide(v[c]);*out++=wide(y[i+1]);
            } else {
                *out++=wide(y[i]);*out++=wide(u[c]);*out++=wide(y[i+1]);*out++=wide(v[c]);
            }
        }
        break;
    }
    case P::V308:case P::V408:case P::V410:
    case P::Ayuv:case P::Y410:case P::Y416:
        for(int row=0;row<h;++row)for(int x=0;x<w;++x){
            int i=row*w+x,c=(row/2)*(w/2)+x/2;
            if(p==P::V308){
                *dest++=v[c];*dest++=y[i];*dest++=u[c];
            } else if(p==P::V408){
                *dest++=u[c];*dest++=y[i];*dest++=v[c];*dest++=235;
            } else if(p==P::V410){
                reinterpret_cast<uint32_t*>(dest)[i]=(uint32_t(v[c])<<24)|(y[i]<<14)|(u[c]<<4);
            } else if(p==P::Ayuv){
                *dest++=v[c];*dest++=u[c];*dest++=y[i];*dest++=255;
            } else if(p==P::Y410){
                reinterpret_cast<uint32_t*>(dest)[i]=0xc0000000u|(uint32_t(v[c])<<22)|(y[i]<<12)|(u[c]<<2);
            } else {
                auto out=reinterpret_cast<uint16_t*>(dest)+4*i;
                out[0]=wide(u[c]);out[1]=wide(y[i]);out[2]=wide(v[c]);out[3]=0xffff;
            }
        }
        break;
    default:return 0;
    }
    return rc?0:f.size();
}
}
