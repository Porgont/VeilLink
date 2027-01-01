#pragma once
#include "pcm.h"
namespace veilmic {
// Keep fractional position across network packets. At most 4800 frames
// for a validated 100 ms input block at either phone sample rate.
struct Converter {
    unsigned phase=0;
    Frame previous{};
    bool primed=false;
    static short mix(short a,short b,unsigned f){
        return short((int(a)*int(rate-f)+int(b)*int(f))/int(rate));
    }
    unsigned convert(const short* input,unsigned n,unsigned hz,Frame* dest){
        if(!input || !dest || (hz!=rate && hz!=44100) || n>hz/10)return 0;
        unsigned count=0;
        for(unsigned i=0;i<n;++i){
            Frame next{input[2*i],input[2*i+1]};
            if(hz==rate){dest[count++]=next;continue;}
            if(!primed){previous=next;primed=true;}
            while(phase<rate){
                dest[count++]={mix(previous.left,next.left,phase),mix(previous.right,next.right,phase)};
                phase+=hz;
            }
            phase-=rate;previous=next;
        }
        return count;
    }
};
}
