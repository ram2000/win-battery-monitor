#include "bridge.h"
#include <wrl.h>
#include <WebView2.h>
#include <dwmapi.h>
#include <wincrypt.h>
#pragma comment(lib,"crypt32.lib")

namespace wbm {
namespace {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
constexpr wchar_t windowClass[]=L"WinBatteryMonitor.Window.1";
constexpr UINT dispatch=WM_APP+43,loadError=WM_APP+44;
struct Host {
    HWND window=nullptr;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    Bridge bridge;
    wstring embedded;
    bool allowed(const wchar_t* uri)const{
        return uri&&(!wcscmp(uri,L"about:blank")||(!embedded.empty()&&embedded==uri));
    }
    std::deque<string> requests;
    bool selftest=false,ready=false,allowFirst=true;
    int exitCode=0;
    bool minimized=false;
    void resize(){
        if(!controller)return;
        RECT rect{};GetClientRect(window,&rect);
        controller->put_Bounds(rect);
    }
    void visibility(bool hidden){
        if(!controller||!web||hidden==minimized)return;
        minimized=hidden;
        ComPtr<ICoreWebView2_3> inactive;
        web.As(&inactive);
        if(hidden){
            controller->put_IsVisible(FALSE);
            if(inactive&&ready)inactive->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>(
                [this](HRESULT,BOOL suspended)->HRESULT{
                    if(suspended&&!minimized&&web){
                        ComPtr<ICoreWebView2_3> visible;
                        if(SUCCEEDED(web.As(&visible)))visible->Resume();
                    }
                    return S_OK;
                }).Get());
        }else{
            if(inactive)inactive->Resume();
            controller->put_IsVisible(TRUE);
        }
    }
    void fail(HRESULT hr){
        if(!window)return;
        PostMessageW(window,loadError,WPARAM(hr),0);
    }
    void setup(ICoreWebView2Controller* created){
        controller=created;
        HRESULT hr=controller->get_CoreWebView2(&web);
        if(FAILED(hr)||!web){fail(hr);return;}
        ComPtr<ICoreWebView2Controller2> second;
        if(SUCCEEDED(controller.As(&second)))second->put_DefaultBackgroundColor({255,13,22,42});
        ComPtr<ICoreWebView2Settings> settings;
        if(SUCCEEDED(web->get_Settings(&settings))){
            settings->put_AreDevToolsEnabled(FALSE);
            settings->put_AreDefaultContextMenusEnabled(FALSE);
            settings->put_AreHostObjectsAllowed(FALSE);
            settings->put_AreDefaultScriptDialogsEnabled(FALSE);
            settings->put_IsStatusBarEnabled(FALSE);
            settings->put_IsWebMessageEnabled(TRUE);
            settings->put_IsZoomControlEnabled(TRUE);
            ComPtr<ICoreWebView2Settings3> s3;
            if(SUCCEEDED(settings.As(&s3)))s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
            ComPtr<ICoreWebView2Settings4> s4;
            if(SUCCEEDED(settings.As(&s4))){s4->put_IsPasswordAutosaveEnabled(FALSE);s4->put_IsGeneralAutofillEnabled(FALSE);}
        }
        EventRegistrationToken token{};
        web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [this](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* a)->HRESULT{
                wchar_t* uri=nullptr;a->get_Uri(&uri);
                bool accept=allowFirst&&allowed(uri);
                if(selftest)console(accept?"Accepted embedded resource":"Unexpected navigation blocked");
                if(uri)CoTaskMemFree(uri);
                if(!accept)a->put_Cancel(TRUE);
                else allowFirst=false;
                return S_OK;
            }).Get(),&token);
        web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* a)->HRESULT{
                return a->put_Handled(TRUE);
            }).Get(),&token);
        web->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2PermissionRequestedEventArgs* a)->HRESULT{
                return a->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
            }).Get(),&token);
        ComPtr<ICoreWebView2_4> web4;
        if(SUCCEEDED(web.As(&web4)))web4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>(
            [](ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs* a)->HRESULT{
                return a->put_Cancel(TRUE);
            }).Get(),&token);
        web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* e)->HRESULT{
                wchar_t* source=nullptr;e->get_Source(&source);
                bool ok=allowed(source);
                if(selftest&&!ok)console("Rejected message source");
                if(source)CoTaskMemFree(source);
                if(!ok||!window)return S_OK;
                wchar_t* raw=nullptr;
                if(SUCCEEDED(e->TryGetWebMessageAsString(&raw))&&raw){
                    if(wcslen(raw)<=180&&requests.size()<32){
                        requests.push_back(utf8(raw));PostMessageW(window,dispatch,0,0);
                    }
                    CoTaskMemFree(raw);
                }
                return S_OK;
            }).Get(),&token);
        resize();
        controller->put_IsVisible(TRUE);
        try{
            const auto utf=resource(101);
            const wstring html=wide(utf);
            // WebView2 exposes the initial NavigateToString event as a data URI on some runtimes.
            // Permit only the exact bundled document and never a second navigation.
            DWORD chars=0;
            auto bytes=reinterpret_cast<const BYTE*>(utf.data());
            DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
            CryptBinaryToStringW(bytes,DWORD(utf.size()),flags,nullptr,&chars);
            wstring encoded(chars,0);
            if(!chars||!CryptBinaryToStringW(bytes,DWORD(utf.size()),flags,encoded.data(),&chars))throw std::runtime_error("Resource");
            encoded.resize(chars);
            embedded=L"data:text/html;charset=utf-8;base64,"+encoded;
            hr=web->NavigateToString(html.c_str());
            if(FAILED(hr))fail(hr);
        }catch(...){fail(E_FAIL);}
    }
    void start(){
        bridge.start(window);
        auto dir=known(FOLDERID_LocalAppData)/L"WinBatteryMonitor"/L"WebView";
        fs::create_directories(dir);
        auto hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,dir.c_str(),nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT h,ICoreWebView2Environment* env)->HRESULT{
                if(!window)return S_OK;
                if(FAILED(h)||!env){fail(h);return S_OK;}
                HRESULT result=env->CreateCoreWebView2Controller(window,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                    [this](HRESULT status,ICoreWebView2Controller* c)->HRESULT{
                        if(!window)return S_OK;
                        if(FAILED(status)||!c)fail(status);
                        else setup(c);
                        return S_OK;
                    }).Get());
                if(FAILED(result))fail(result);
                return S_OK;
            }).Get());
        if(FAILED(hr))fail(hr);
        SetTimer(window,1,30000,nullptr);
    }
    void receive(){
        if(requests.empty())return;
        auto raw=requests.front();requests.pop_front();
        if(raw.starts_with("ready|")){
            ready=true;KillTimer(window,1);
            if(!selftest&&IsIconic(window)){minimized=false;visibility(true);}
            if(selftest){
                console("WebView2 "+raw);
                exitCode=raw.starts_with("ready|ok|")?0:1;
                PostMessageW(window,WM_CLOSE,0,0);
            }
        }else if(!selftest||raw.find("|snapshot|")!=string::npos)bridge.receive(raw);
    }
    void close(){
        KillTimer(window,1);
        if(controller){controller->Close();controller.Reset();}
        web.Reset();window=nullptr;
        bridge.stop();
    }
};
Host host;
LRESULT CALLBACK procedure(HWND window,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
        case WM_GETMINMAXINFO:{
            auto limits=reinterpret_cast<MINMAXINFO*>(lp);
            int dpi=int(GetDpiForWindow(window));
            limits->ptMinTrackSize={MulDiv(408,dpi,96),MulDiv(520,dpi,96)};
            return 0;
        }
        case WM_DPICHANGED:{
            auto pos=reinterpret_cast<RECT*>(lp);
            SetWindowPos(window,nullptr,pos->left,pos->top,pos->right-pos->left,pos->bottom-pos->top,SWP_NOZORDER|SWP_NOACTIVATE);
            return 0;
        }
        case WM_SIZE:
            host.visibility(wp==SIZE_MINIMIZED);
            host.resize();return 0;
        case WM_MOVE:
            if(host.controller)host.controller->NotifyParentWindowPositionChanged();
            return 0;
        case WM_SETFOCUS:
            if(host.controller)host.controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            return 0;
        case resultsReady:
            for(auto& msgOut:host.bridge.take())if(host.web){
                const auto status=host.web->PostWebMessageAsJson(wide(msgOut).c_str());
                if(host.selftest)console("Reply "+to_string(status)+" bytes "+to_string(msgOut.size()));
            }
            return 0;
        case dispatch:host.receive();return 0;
        case WM_TIMER:
            if(wp==1&&!host.ready){KillTimer(window,1);host.fail(HRESULT_FROM_WIN32(ERROR_TIMEOUT));}
            return 0;
        case loadError:{
            KillTimer(window,1);
            wchar_t message[400]{};
            swprintf_s(message,L"Die Oberfläche konnte nicht geladen werden (0x%08X).\n"
                L"Bitte die Microsoft Edge WebView2 Runtime prüfen.",unsigned(wp));
            host.exitCode=1;
            if(host.selftest)console(utf8(message));
            else MessageBoxW(window,message,displayName,MB_ICONERROR);
            DestroyWindow(window);return 0;
        }
        case WM_DESTROY:host.close();PostQuitMessage(host.exitCode);return 0;
    }
    return DefWindowProcW(window,msg,wp,lp);
}
}
int openWindow(bool selftest){
    host.selftest=selftest;
    Handle mutex(CreateMutexW(nullptr,FALSE,selftest?L"Local\\WinBatteryMonitor.Test.1":L"Local\\WinBatteryMonitor.Window.1"));
    if(!mutex.valid())return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        if(selftest)return 2;
        auto current=FindWindowW(windowClass,displayName);
        if(current){ShowWindow(current,SW_RESTORE);SetForegroundWindow(current);}
        return 0;
    }
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    HINSTANCE inst=GetModuleHandleW(nullptr);
    WNDCLASSEXW cls{sizeof(cls)};
    cls.hInstance=inst;cls.lpfnWndProc=procedure;cls.lpszClassName=selftest?L"WBM.Test":windowClass;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(1));cls.hIconSm=cls.hIcon;
    cls.hbrBackground=CreateSolidBrush(RGB(13,22,42));
    if(!RegisterClassExW(&cls))return 1;
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int dpi=int(GetDpiForSystem());
    int w=std::min<int>(work.right-work.left-20,MulDiv(1040,dpi,96));
    int h=std::min<int>(work.bottom-work.top-18,MulDiv(820,dpi,96));
    auto window=CreateWindowExW(0,cls.lpszClassName,displayName,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        (work.right+work.left-w)/2,(work.bottom+work.top-h)/2,w,h,nullptr,nullptr,inst,nullptr);
    if(!window)return 1;
    BOOL dark=TRUE;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    host.window=window;
    if(!selftest){ShowWindow(window,SW_SHOWNORMAL);UpdateWindow(window);}
    try{host.start();}catch(...){host.fail(E_FAIL);}
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    UnregisterClassW(cls.lpszClassName,inst);DeleteObject(cls.hbrBackground);
    CoUninitialize();return host.exitCode;
}
}
