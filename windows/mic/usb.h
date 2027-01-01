#pragma once
#include <windows.h>
#include <shlobj.h>
#include <string>
#include "pcm.h"

namespace veilmic {
class UsbMicrophone {
    using Start = void* (__cdecl*)(const wchar_t*, size_t);
    using Write = bool (__cdecl*)(void*, const Frame*, size_t);
    using Control = void (__cdecl*)(void*);

    HMODULE library=nullptr;
    Start start=nullptr;
    Write write=nullptr;
    Control clear=nullptr, stop=nullptr;
    void* handle=nullptr;

    static std::wstring clientPath() {
        PWSTR directory=nullptr;
        if(FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64,KF_FLAG_DONT_VERIFY,nullptr,&directory)))return {};
        std::wstring path(directory);
        CoTaskMemFree(directory);
        path+=L"\\USBip\\usbip.exe";
        return GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES ? path : std::wstring{};
    }
public:
    static bool available() {
        if(clientPath().empty())return false;
        // This is installed by the upstream, signed driver package.
        HKEY service=nullptr;
        auto result=RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Services\\usbip2_ude",0,KEY_READ,&service);
        if(service)RegCloseKey(service);
        return result==ERROR_SUCCESS;
    }
    HRESULT open() {
        if(handle)return S_OK;
        const auto path=clientPath();
        if(path.empty())return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        if(!library){
            library=LoadLibraryExW(L"veil_usb_mic.dll",nullptr,
                LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
            if(!library)return HRESULT_FROM_WIN32(GetLastError());
            start=reinterpret_cast<Start>(GetProcAddress(library,"veil_usb_mic_start"));
            write=reinterpret_cast<Write>(GetProcAddress(library,"veil_usb_mic_write"));
            clear=reinterpret_cast<Control>(GetProcAddress(library,"veil_usb_mic_clear"));
            stop=reinterpret_cast<Control>(GetProcAddress(library,"veil_usb_mic_stop"));
        }
        if(!start || !write || !clear || !stop)return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
        handle=start(path.data(),path.size());
        return handle ? S_OK : E_FAIL;
    }
    bool ready() const {return handle!=nullptr;}
    bool push(const Frame* data,unsigned count) {return handle && write(handle,data,count);}
    void silence(){if(handle)clear(handle);}
    void close(){
        if(handle){
            stop(handle);
            handle=nullptr;
        }
    }
    // The module stays loaded because server threads may still be exiting
    // after a socket is closed. The OS releases it at process exit.
};
}
