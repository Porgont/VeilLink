#include <windows.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <newdev.h>
#include <cwchar>
#include <string>

namespace {
constexpr wchar_t hardwareId[]=L"ROOT\\VEILLINKMIC";
constexpr GUID mediaClass={0x4d36e96c,0xe325,0x11ce,{0xbf,0xc1,0x08,0x00,0x2b,0xe1,0x03,0x18}};

class DeviceList {
public:
    HDEVINFO handle;
    explicit DeviceList(HDEVINFO list) : handle(list) {}
    ~DeviceList(){if(handle!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(handle);}
    DeviceList(const DeviceList&)=delete;
    DeviceList& operator=(const DeviceList&)=delete;
};

bool isVeilLink(HDEVINFO devices, SP_DEVINFO_DATA& device) {
    wchar_t ids[256]{};
    DWORD type=0;
    return SetupDiGetDeviceRegistryPropertyW(devices,&device,SPDRP_HARDWAREID,&type,
        reinterpret_cast<PBYTE>(ids),sizeof(ids)-sizeof(wchar_t),nullptr) &&
        type==REG_MULTI_SZ && !_wcsicmp(ids,hardwareId);
}

DWORD findDevice(HDEVINFO devices, SP_DEVINFO_DATA& device) {
    for(DWORD i=0;;++i) {
        if(!SetupDiEnumDeviceInfo(devices,i,&device))return GetLastError();
        if(isVeilLink(devices,device))return ERROR_SUCCESS;
    }
}

std::wstring packageInf() {
    wchar_t exe[32768];
    DWORD n=GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));
    if(!n || n>=ARRAYSIZE(exe))return {};
    std::wstring path(exe,n);
    return path.substr(0,path.find_last_of(L'\\')+1)+L"VeilMic.inf";
}

DWORD verifyPackage(const std::wstring& inf) {
    if(inf.empty())return ERROR_FILE_NOT_FOUND;
    SP_INF_SIGNER_INFO_W signer{};
    signer.cbSize=sizeof(signer);
    return SetupVerifyInfFileW(inf.c_str(),nullptr,&signer) ? ERROR_SUCCESS : GetLastError();
}

DWORD install(BOOL& reboot) {
    auto inf=packageInf();
    DWORD verification=verifyPackage(inf);
    if(verification!=ERROR_SUCCESS)return verification;

    DeviceList devices(SetupDiGetClassDevsW(&mediaClass,nullptr,nullptr,0));
    if(devices.handle==INVALID_HANDLE_VALUE)return GetLastError();
    SP_DEVINFO_DATA device{};
    device.cbSize=sizeof(device);
    DWORD status=findDevice(devices.handle,device);
    if(status!=ERROR_SUCCESS && status!=ERROR_NO_MORE_ITEMS)return status;
    const bool createDevice=status==ERROR_NO_MORE_ITEMS;

    if(createDevice) {
        if(!SetupDiCreateDeviceInfoW(devices.handle,L"VeilLinkMic",&mediaClass,L"VeilLink Microphone",
              nullptr,DICD_GENERATE_ID,&device))return GetLastError();
        // REG_MULTI_SZ with one hardware ID and a double NUL terminator.
        constexpr wchar_t ids[]=L"ROOT\\VEILLINKMIC\0";
        if(!SetupDiSetDeviceRegistryPropertyW(devices.handle,&device,SPDRP_HARDWAREID,
              reinterpret_cast<const BYTE*>(ids),sizeof(ids)) ||
           !SetupDiCallClassInstaller(DIF_REGISTERDEVICE,devices.handle,&device))
            return GetLastError();
    }
    if(!DiInstallDriverW(nullptr,inf.c_str(),0,&reboot)) {
        status=GetLastError();
    } else if(!reboot) {
        ULONG flags=0,problem=0;
        if(CM_Get_DevNode_Status(&flags,&problem,device.DevInst,0)!=CR_SUCCESS || !(flags&DN_STARTED))
            status=problem==CM_PROB_UNSIGNED_DRIVER ? ERROR_INVALID_IMAGE_HASH : ERROR_NOT_READY;
        else
            status=ERROR_SUCCESS;
    } else {
        status=ERROR_SUCCESS;
    }
    if(status!=ERROR_SUCCESS && createDevice) {
        BOOL removeReboot=FALSE;
        if(DiUninstallDevice(nullptr,devices.handle,&device,0,&removeReboot) && removeReboot)reboot=TRUE;
    }
    return status;
}

DWORD remove(BOOL& reboot) {
    DeviceList devices(SetupDiGetClassDevsW(&mediaClass,nullptr,nullptr,0));
    if(devices.handle==INVALID_HANDLE_VALUE)return GetLastError();
    SP_DEVINFO_DATA device{};
    device.cbSize=sizeof(device);
    DWORD status=findDevice(devices.handle,device);
    if(status==ERROR_NO_MORE_ITEMS)return ERROR_SUCCESS;
    if(status!=ERROR_SUCCESS)return status;
    return DiUninstallDevice(nullptr,devices.handle,&device,0,&reboot) ? ERROR_SUCCESS : GetLastError();
}
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR command,int) {
    if(!wcscmp(command,L"--verify"))return int(verifyPackage(packageInf()));
    BOOL reboot=FALSE;
    bool removing=!wcscmp(command,L"--remove");
    if(!removing && wcscmp(command,L"--install"))return ERROR_INVALID_PARAMETER;
    auto result=removing ? remove(reboot) : install(reboot);
    if(result==ERROR_SUCCESS && reboot)return ERROR_SUCCESS_REBOOT_REQUIRED;
    return int(result);
}
