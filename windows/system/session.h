#pragma once
#include "media.h"
#include "publisher.h"

namespace veil::systemcam {
// Create a device scoped to this user and to the lifetime of this object.
// All methods run on an MTA worker that has already called MFStartup.
class Session {
    ComPtr<IMFVirtualCamera> camera;
    Publisher publisher;
    HRESULT error=S_OK;
    bool started=false;
public:
    ~Session(){close();}
    HRESULT lastError() const {return error;}
    State open(unsigned fps=20){
        close();
#if !defined(VEILLINK_TEST_BUS) || defined(VEILLINK_TEST_FRAME_SERVER)
        BOOL supported=FALSE;
        error=MFIsVirtualCameraTypeSupported(MFVirtualCameraType_SoftwareCameraSource,&supported);
        if(FAILED(error)||!supported)return State::Unavailable;
#endif
        GUID channel{};
        error=CoCreateGuid(&channel);
        if(FAILED(error))return State::Error;
        auto s=publisher.open(channel);
        if(s!=State::Ready)return s;
#if defined(VEILLINK_TEST_BUS) && !defined(VEILLINK_TEST_FRAME_SERVER)
        // UI regression tests run the real publisher without adding a camera.
        (void)fps;
        return publisher.status();
#else
        wchar_t cls[40]{};StringFromGUID2(sourceId,cls,40);
#ifdef VEILLINK_TEST_BUS
        constexpr auto title=L"VeilLink Test";
#else
        constexpr auto title=L"VeilLink";
#endif
        error=MFCreateVirtualCamera(MFVirtualCameraType_SoftwareCameraSource,
            MFVirtualCameraLifetime_Session,MFVirtualCameraAccess_CurrentUser,title,cls,nullptr,0,&camera);
        if(SUCCEEDED(error))error=camera->SetGUID(channelKey,channel);
        if(SUCCEEDED(error))error=camera->SetUINT32(rateKey,fps==30?30:20);
        if(SUCCEEDED(error))error=camera->Start(nullptr);
        if(FAILED(error)){close();return State::Error;}
        started=true;
        return publisher.status();
#endif
    }
    State status() const {return publisher.status();}
    DWORD count() const {return publisher.count();}
    void close() noexcept {
        publisher.close();
        if(camera){
            if(started)camera->Stop();
            camera->Shutdown();camera.Reset();
        }
        started=false;
    }
};
}
