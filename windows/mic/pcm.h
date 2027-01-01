#pragma once
// Common wire format, always 48 kHz signed interleaved PCM16.
namespace veilmic {
struct Frame { short left, right; };
static_assert(sizeof(Frame)==4);
constexpr unsigned rate=48000, quantum=480, capacity=rate/8;
constexpr unsigned expiryMs=150;
struct Buffer {
    unsigned long long written;
    Frame ring[capacity];
    void push(const Frame* src,unsigned n){
        for(unsigned i=0;i<n;++i)ring[(written+i)%capacity]=src[i];
        written+=n;
    }
    // Each reader has its own cursor. Never replay consumed samples and
    // skip to live audio after an overrun or a long downstream pause.
    unsigned read(unsigned long long& cursor,Frame* out,unsigned n) const {
        const auto end=written;
        if(cursor>end || end-cursor>capacity)cursor=end>quantum*2?end-quantum*2:0;
        unsigned got=0;
        while(got<n && cursor<end)out[got++]=ring[cursor++%capacity];
        for(unsigned i=got;i<n;++i)out[i]={};
        return got;
    }
};
}
