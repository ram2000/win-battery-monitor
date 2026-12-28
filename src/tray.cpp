#include "monitor.h"
#include <windowsx.h>
namespace wbm {
namespace {
constexpr wchar_t trayClass[]=L"WinBatteryMonitor.Tray.1";
constexpr UINT callback=WM_APP+10,failed=WM_APP+11;
UINT taskbar=0;
NOTIFYICONDATAW icon{};
void update(bool add){
    SYSTEM_POWER_STATUS status{};
    wstring tip=displayName;
    if(GetSystemPowerStatus(&status)){
        if(status.BatteryLifePercent<=100)tip+=L"\n"+std::to_wstring(status.BatteryLifePercent)+L" %";
        if(status.BatteryFlag!=255&&(status.BatteryFlag&8))tip+=L" · Wird geladen";
        else if(status.ACLineStatus==1)tip+=L" · Netzbetrieb";
        else if(status.ACLineStatus==0){
            tip+=L" · Akkubetrieb";
            if(status.BatteryLifeTime>0 && status.BatteryLifeTime<7*86400){
                DWORD mins=(status.BatteryLifeTime+30)/60;
                tip+=L"\nWindows-Prognose ca. "+std::to_wstring(mins/60)+L" h "+std::to_wstring(mins%60)+L" min";
            }
        }
    }
    if(sessionOnly)tip+=L"\nAufzeichnung ab Anmeldung";
    wcscpy_s(icon.szTip,tip.c_str());
    if(add||!Shell_NotifyIconW(NIM_MODIFY,&icon)){
        if(Shell_NotifyIconW(NIM_ADD,&icon)){
            icon.uVersion=NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION,&icon);
        }
    }
}
void show(HWND window){
    try{launch(sessionOnly?L"--session-show":L"--show");}
    catch(...){MessageBoxW(window,L"Das Fenster konnte nicht geöffnet werden.",displayName,MB_ICONERROR);}
}
void menu(HWND window){
    POINT pt{};GetCursorPos(&pt);
    HMENU m=CreatePopupMenu();
    AppendMenuW(m,MF_STRING,1,L"Win Battery Monitor öffnen");
    SetMenuDefaultItem(m,1,FALSE);
    AppendMenuW(m,MF_STRING,2,L"Jetzt messen");
    AppendMenuW(m,MF_SEPARATOR,0,nullptr);
    AppendMenuW(m,MF_STRING,3,sessionOnly?L"Aufzeichnung und Symbol beenden":L"Nur Symbol beenden");
    SetForegroundWindow(window);
    auto command=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_BOTTOMALIGN,pt.x,pt.y,0,window,nullptr);
    DestroyMenu(m);PostMessageW(window,WM_NULL,0,0);
    if(command==1)show(window);
    else if(command==2)requestSample();
    else if(command==3)DestroyWindow(window);
}
LRESULT CALLBACK procedure(HWND window,UINT message,WPARAM wp,LPARAM lp){
    if(message==taskbar&&taskbar){update(true);return 0;}
    switch(message){
        case WM_POWERBROADCAST:
            if(sessionOnly)signalCollector(DWORD(wp));
            if(wp!=PBT_APMSUSPEND)update(false);
            return TRUE;
        case callback:
            if(LOWORD(lp)==NIN_SELECT||LOWORD(lp)==NIN_KEYSELECT)show(window);
            if(LOWORD(lp)==WM_CONTEXTMENU)menu(window);
            return 0;
        case failed:
            MessageBoxW(window,L"Die Aufzeichnung konnte nicht starten. Bitte Datenordner prüfen.",displayName,MB_ICONWARNING);
            DestroyWindow(window);return 0;
        case WM_ENDSESSION:if(wp)DestroyWindow(window);return 0;
        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE,&icon);
            if(sessionOnly)signalCollector(endSession);
            PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}
}
int runTray(){
    Handle mutex(CreateMutexW(nullptr,FALSE,L"Local\\WinBatteryMonitor.Tray.1"));
    if(!mutex.valid()||GetLastError()==ERROR_ALREADY_EXISTS)return 0;
    HINSTANCE inst=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};cls.hInstance=inst;cls.lpfnWndProc=procedure;cls.lpszClassName=trayClass;
    if(!RegisterClassW(&cls))return 1;
    taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    HWND window=CreateWindowExW(WS_EX_TOOLWINDOW,trayClass,displayName,WS_POPUP,
                                0,0,0,0,nullptr,nullptr,inst,nullptr);
    if(!window)return 1;
    icon.cbSize=sizeof(icon);icon.hWnd=window;icon.uID=1;icon.uFlags=NIF_MESSAGE|NIF_TIP|NIF_ICON|NIF_SHOWTIP;
    icon.uCallbackMessage=callback;
    int pixels=GetSystemMetrics(SM_CXSMICON);
    icon.hIcon=HICON(LoadImageW(inst,MAKEINTRESOURCEW(1),IMAGE_ICON,pixels,pixels,LR_DEFAULTCOLOR));
    update(true);
    vector<HPOWERNOTIFY> notify;
    const GUID* settings[]={&GUID_ACDC_POWER_SOURCE,&GUID_BATTERY_PERCENTAGE_REMAINING,&GUID_ACTIVE_POWERSCHEME,
        &GUID_POWER_SAVING_STATUS,&GUID_PROCESSOR_THROTTLE_MAXIMUM,&GUID_PROCESSOR_THROTTLE_MINIMUM,
        &GUID_PROCESSOR_PERF_BOOST_MODE,&GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE};
    for(size_t i=0;i<(sessionOnly?std::size(settings):2);++i){
        auto h=RegisterPowerSettingNotification(window,settings[i],DEVICE_NOTIFY_WINDOW_HANDLE);
        if(h)notify.push_back(h);
    }
    std::thread worker;
    if(sessionOnly)worker=std::thread([window]{if(sessionCollector())PostMessageW(window,failed,0,0);});
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    for(auto h:notify)UnregisterPowerSettingNotification(h);
    if(worker.joinable()){signalCollector(endSession);worker.join();}
    if(icon.hIcon)DestroyIcon(icon.hIcon);
    return 0;
}
}
