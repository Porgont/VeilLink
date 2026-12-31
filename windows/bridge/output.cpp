#include "obs.h"
#include <windowsx.h>
using Output=veil::ObsOutput;
using State=Output::State;

namespace {
Output stream;
HWND toggle,light;
HFONT normal,heading,medium;
int dpi=96;
int px(int n){return MulDiv(n,dpi,96);}
constexpr COLORREF ink=RGB(13,38,55),muted=RGB(84,104,123),teal=RGB(0,119,98),warn=RGB(165,74,6);
bool installed(){
    wchar_t path[32768];DWORD len=sizeof(path);
    return RegGetValueW(HKEY_CLASSES_ROOT,L"CLSID\\{A3FCE0F5-3493-419F-958A-ABA1250EC20B}\\InprocServer32",
        nullptr,RRF_RT_REG_SZ,nullptr,path,&len)==ERROR_SUCCESS && GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES;
}
HFONT makeFont(int size,int weight){
    return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
}
void text(HDC dc,LPCWSTR str,int top,int height,HFONT font,COLORREF color){
    RECT r{px(24),px(top),px(468),px(top+height)};
    auto old=SelectObject(dc,font);SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,str,-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(dc,old);
}
State shown=State::Off;
const wchar_t* message(){
    switch(shown){
    case State::NoSource:return L"没有手机画面。请先在 VeilLink 开始传输。";
    case State::Restricted:return L"已开启单程序保护，无法启动共享输出。";
    case State::Busy:return L"OBS 虚拟相机正在使用，已保留原输出。";
    case State::Cut:return L"已切断。需要手动重新开启。";
    case State::Failed:return L"启动失败，请关闭使用 OBS 输出的程序后重试。";
    case State::Running:return L"正在输出到 OBS Virtual Camera";
    default:return L"已停止输出";
    }
}
void refresh(HWND win){
    shown=stream.status();
    bool on=shown==State::Running;
    EnableWindow(light,!on);
    SetWindowTextW(toggle,on?L"立即停止输出":L"开启兼容输出");
    InvalidateRect(win,nullptr,TRUE);
}
LRESULT CALLBACK procedure(HWND win,UINT id,WPARAM wp,LPARAM lp){
    switch(id){
    case WM_CREATE:
        light=CreateWindowW(L"BUTTON",L"轻量档    640 × 480 · 20 帧     取消勾选用 30 帧",
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,px(24),px(139),px(442),px(32),
            win,reinterpret_cast<HMENU>(11),nullptr,nullptr);
        Button_SetCheck(light,BST_CHECKED);
        SendMessageW(light,WM_SETFONT,WPARAM(normal),TRUE);
        toggle=CreateWindowW(L"BUTTON",L"开启兼容输出",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            px(24),px(271),px(444),px(48),win,reinterpret_cast<HMENU>(12),nullptr,nullptr);
        SetTimer(win,1,180,nullptr);
        return 0;
    case WM_CTLCOLORSTATIC:
        SetTextColor(HDC(wp),ink);SetBkColor(HDC(wp),RGB(255,255,255));
        return LRESULT(GetStockObject(WHITE_BRUSH));
    case WM_COMMAND:
        if(LOWORD(wp)==12 && HIWORD(wp)==BN_CLICKED){
            if(shown==State::Running)stream.close();
            else if(!installed()){
                MessageBoxW(win,L"请先安装带有 OBS Virtual Camera 组件的 OBS Studio。",L"VeilLink",MB_ICONINFORMATION);
            }else stream.open(Button_GetCheck(light)==BST_CHECKED);
            refresh(win);
        }
        return 0;
    case WM_TIMER:
        if(shown!=stream.status())refresh(win);
        return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps{};auto dc=BeginPaint(win,&ps);
        text(dc,L"虚拟相机兼容输出",15,40,heading,ink);
        text(dc,message(),59,30,medium,shown==State::Running?teal:shown==State::Off?muted:warn);
        text(dc,L"先启动 VeilLink 传输，再开启输出。无需打开 OBS。",92,23,normal,muted);
        text(dc,L"在 VRChat 里选 OBS Virtual Camera，先用平衡画质。",115,23,normal,muted);
        text(dc,L"隐私提醒",177,26,medium,warn);
        text(dc,L"开启后，其他应用也可读取真人画面。请勿把它加入直播。",206,24,normal,warn);
        text(dc,L"关闭此窗口即停传。主程序紧急切断时也会停止。",231,24,normal,muted);
        EndPaint(win,&ps);return 0;
    }
    case WM_DRAWITEM:{
        auto& b=*reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        HBRUSH bg=CreateSolidBrush(shown==State::Running?RGB(183,40,55):teal);
        auto old=SelectObject(b.hDC,bg),pen=SelectObject(b.hDC,GetStockObject(NULL_PEN));
        RoundRect(b.hDC,0,0,b.rcItem.right,b.rcItem.bottom,px(18),px(18));
        SelectObject(b.hDC,old);SelectObject(b.hDC,pen);DeleteObject(bg);
        auto f=SelectObject(b.hDC,medium);
        SetTextColor(b.hDC,RGB(255,255,255));SetBkMode(b.hDC,TRANSPARENT);
        wchar_t label[64]{};GetWindowTextW(toggle,label,64);
        DrawTextW(b.hDC,label,-1,&b.rcItem,DT_VCENTER|DT_CENTER|DT_SINGLELINE);
        if(b.itemState&ODS_FOCUS){InflateRect(&b.rcItem,-px(5),-px(5));DrawFocusRect(b.hDC,&b.rcItem);}
        SelectObject(b.hDC,f);
        return TRUE;
    }
    case WM_ENDSESSION:if(wp)stream.close();return 0;
    case WM_DESTROY:
        KillTimer(win,1);stream.close();PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(win,id,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE module,HINSTANCE,LPWSTR,int show){
    SetProcessDPIAware();dpi=GetDpiForSystem();
    WNDCLASSW cls{};cls.lpfnWndProc=procedure;cls.hInstance=module;
    cls.lpszClassName=L"VeilLinkCameraOutput";
    cls.hbrBackground=HBRUSH(GetStockObject(WHITE_BRUSH));
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon=LoadIconW(module,MAKEINTRESOURCE(1));
    if(!RegisterClassW(&cls))return 1;
    normal=makeFont(14,FW_NORMAL);heading=makeFont(22,FW_BOLD);medium=makeFont(16,FW_SEMIBOLD);
    RECT r{0,0,px(492),px(342)};
    constexpr DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    AdjustWindowRect(&r,style,FALSE);
    HWND win=CreateWindowW(cls.lpszClassName,L"VeilLink  ·  OBS Virtual Camera",style,CW_USEDEFAULT,
        CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,nullptr,nullptr,module,nullptr);
    if(!win)return 2;
    ShowWindow(win,show);
    MSG m{};
    while(GetMessageW(&m,nullptr,0,0)>0){
        if(!IsDialogMessageW(win,&m)){TranslateMessage(&m);DispatchMessageW(&m);}
    }
    DeleteObject(normal);DeleteObject(medium);DeleteObject(heading);
    return 0;
}
