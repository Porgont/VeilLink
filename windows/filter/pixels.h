#pragma once
#include "modes.h"
#include <memory>

namespace veil {
class Encoder {
public:
    virtual ~Encoder()=default;
    virtual DWORD write(BYTE* dest,const BYTE* i420)=0;
};
std::unique_ptr<Encoder> createEncoder(const Format& f);

// One writer per connected capture thread. Only the selected packing is run.
class PixelWriter {
    Format f;
    std::vector<BYTE> scratch, blackPacket;
    std::unique_ptr<Encoder> encoder;
    DWORD raw(BYTE* dest,const BYTE* y);
    DWORD packedRgb(BYTE* dest,const BYTE* y);
    DWORD legacy(BYTE* dest,const BYTE* y);
    void clearTail(BYTE* dest,DWORD length) const;
public:
    explicit PixelWriter(const Format& format);
    DWORD write(BYTE* dest,const BYTE* i420);
    DWORD black(BYTE* dest) const;
    bool ready() const {return !f.pixel->compressed() || !blackPacket.empty();}
};
}
