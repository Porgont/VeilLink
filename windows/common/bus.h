#pragma once
#include <windows.h>
#include <cstdint>
#include <algorithm>
#ifdef VEILLINK_TEST_BUS
#include <string>
#endif

// A single producer, many capture programs. Readers never wait on a dead process.
// Use the same offsets in the 32 and 64 bit DLLs. Pixel layout is tightly packed I420.
namespace veil {
#ifdef VEILLINK_TEST_BUS
// The standalone DirectShow pixel test uses a separate process-local fixture.
inline const std::wstring testName=L"Local\\VeilLink.Test.Camera."+std::to_wstring(GetCurrentProcessId());
inline const wchar_t* const busName=testName.c_str();
#else
constexpr wchar_t busName[] = L"Local\\VeilLink.Camera.v2.64b03d7e";
#endif
constexpr uint32_t version = 0x564C0002;
// DirectShow and the optional OBS bridge (including older builds) check
// 'version'. A different tag keeps those readers black in system mode.
constexpr uint32_t systemVersion = 0x564C5301;
constexpr uint32_t maxArea = 4096u * 2304;
constexpr uint32_t expiryMs = 500;
inline bool dimensions(uint32_t w, uint32_t h) {
    return w >= 16 && h >= 16 && w <= 4096 && h <= 4096 &&
           !(w & 1) && !(h & 1) && w*h <= maxArea;
}
struct alignas(64) Bus {
    volatile LONG seq;
    uint32_t tag, tick, w, h, fps, enabled;
    // Previously reserved words. Older publishers use zero (automatic).
    uint32_t preferred, privacyEpoch;
    // Use reserved header space. Existing DirectShow / OBS readers keep
    // their original offsets and 32-bit tick. The system device may now
    // outlive a phone connection or even a complete 32-bit clock cycle.
    uint32_t inputEpoch;
    uint64_t frameTime;
    uint32_t reserved[4];
    uint8_t planes[maxArea * 3 / 2];
    wchar_t allowed[1024];
    void begin() { InterlockedIncrement(&seq); }
    void end() { InterlockedIncrement(&seq); }
    void stamp(uint64_t now=GetTickCount64()) {
        frameTime=now;tick=static_cast<uint32_t>(now);
    }
    void clear(bool keepSystemDevice=false) {
        begin();
        enabled=0;stamp(0);++inputEpoch;
        if(!keepSystemDevice || tag!=systemVersion || allowed[0]){
            tag=version;++privacyEpoch;
        }
        if (dimensions(w,h)) SecureZeroMemory(planes, w*h*3/2);
        end();
    }
};
static_assert(offsetof(Bus,planes)==64);
struct Mapping {
    HANDLE handle{};
    Bus* bus{};
    Mapping() = default;
    Mapping(const Mapping&) = delete;
    ~Mapping() {
        if(bus) UnmapViewOfFile(bus);
        if(handle) CloseHandle(handle);
    }
    bool open(bool writer) {
        if (bus) return true;
        handle = writer ? CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,
                              sizeof(Bus),busName)
                        : OpenFileMappingW(FILE_MAP_READ,FALSE,busName);
        if(!handle) return false;
        bus = static_cast<Bus*>(MapViewOfFile(handle,writer?FILE_MAP_ALL_ACCESS:FILE_MAP_READ,0,0,sizeof(Bus)));
        if(!bus) { CloseHandle(handle); handle=nullptr; return false; }
        if(writer) {
            // Recover a mapping retained by a reader if a producer died mid-write.
            InterlockedExchange(&bus->seq,1);
            bus->enabled=0; bus->stamp(0); bus->tag=version; bus->preferred=0;
            ++bus->privacyEpoch; ++bus->inputEpoch;
            if (dimensions(bus->w,bus->h)) SecureZeroMemory(bus->planes, bus->w*bus->h*3/2);
            bus->w=0; bus->h=0; bus->fps=0;
            bus->end();
        }
        return true;
    }
};
}
