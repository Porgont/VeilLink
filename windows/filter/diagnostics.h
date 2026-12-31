#pragma once
#include "modes.h"

namespace veil {
// A local observer can create this short-lived mapping to troubleshoot a failed
// camera open. Never record frame data, paths, pairing secrets or audio.
struct CameraLog {
    struct Entry {
        volatile LONG commit;
        DWORD tick, pid;
        char event[20];
        DWORD code, subtype, width, height, interval, detail;
    };
    static_assert(sizeof(Entry)==56);
    volatile LONG head;
    DWORD signature;
    Entry log[256];
    static void emit(const char* event,HRESULT result=S_OK,const Format* f=nullptr,DWORD detail=0,
                     DWORD subtype=0){
        DWORD saved=GetLastError();
        HANDLE h=OpenFileMappingW(FILE_MAP_WRITE,FALSE,L"Local\\VeilLink.Camera.Diagnostics.v1");
        if(h){
            auto* p=static_cast<CameraLog*>(MapViewOfFile(h,FILE_MAP_WRITE,0,0,sizeof(CameraLog)));
            if(p){
                if(p->signature==0x564c4301u){
                    LONG seq=InterlockedIncrement(&p->head);
                    auto& e=p->log[(DWORD(seq)-1)%std::size(p->log)];
                    InterlockedExchange(&e.commit,0);
                    e.tick=GetTickCount();e.pid=GetCurrentProcessId();
                    strncpy_s(e.event,event,_TRUNCATE);
                    e.code=result;e.subtype=f?f->subtype().Data1:subtype;
                    e.width=f?f->w:0;e.height=f?f->h:0;e.interval=f?DWORD(f->interval):0;
                    e.detail=detail;
                    InterlockedExchange(&e.commit,seq);
                }
                UnmapViewOfFile(p);
            }
            CloseHandle(h);
        }
        SetLastError(saved);
    }
};
}
