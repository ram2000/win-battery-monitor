#include "monitor.h"
namespace wbm {
void console(const string& msg){
    HANDLE output=GetStdHandle(STD_OUTPUT_HANDLE);
    if(!output||output==INVALID_HANDLE_VALUE)return;
    string data=msg+"\r\n";
    DWORD bytes=0;
    WriteFile(output,data.data(),DWORD(data.size()),&bytes,nullptr);
}
static int run(const vector<wstring>& args){
    wstring mode=args.size()>1?args[1]:L"--show";
    if(mode==L"--service"||mode==L"--session"||mode==L"--tray"){
        // Opt in for the monitor process only. Neither the system plan nor
        // another application's scheduling policy is changed.
        PROCESS_POWER_THROTTLING_STATE eco{};
        eco.Version=PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        eco.ControlMask=eco.StateMask=PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        SetProcessInformation(GetCurrentProcess(),ProcessPowerThrottling,&eco,sizeof(eco));
    }
    if(mode==L"--service")return startService();
    if(mode==L"--tray-status"||mode==L"--close"){
        HWND tray=FindWindowW(L"WinBatteryMonitor.Tray.1",displayName);
        if(mode==L"--close"){
            if(auto ui=FindWindowW(L"WinBatteryMonitor.Window.1",displayName))PostMessageW(ui,WM_CLOSE,0,0);
            if(tray)PostMessageW(tray,WM_CLOSE,0,0);
            return 0;
        }
        NOTIFYICONIDENTIFIER icon{sizeof(icon)};
        icon.hWnd=tray;icon.uID=1;RECT rect{};
        const bool present=tray&&SUCCEEDED(Shell_NotifyIconGetRect(&icon,&rect));
        console(string("{\"tray\":")+(tray?"true":"false")+",\"shell_icon\":"+(present?"true":"false")+"}");
        return tray?0:1;
    }
    if(mode.starts_with(L"--session"))useSession();
    if(mode==L"--session"&&serviceRunning()){
        sessionOnly=false;localData({});return runTray();
    }
    if(mode==L"--tray"||mode==L"--session")return runTray();
    if(mode==L"--show"||mode==L"--session-show"){
        if(!sessionOnly&&!serviceRunning()&&!fs::exists(dataDir()/L"history.sqlite")&&
            fs::exists(known(FOLDERID_LocalAppData)/L"WinBatteryMonitor"/L"data"/L"history.sqlite"))useSession();
        if(!fs::exists(dataDir()/L"history.sqlite"))
            throw std::runtime_error("Bitte zuerst Install.cmd aus dem vollständig entpackten ZIP starten.");
        return openWindow();
    }
    if(mode==L"--selftest-ui"||mode==L"--session-selftest-ui")return openWindow(true);
    if(mode==L"--init"||mode==L"--session-init")
        return initData(args.size()>2?asInt(utf8(args[2])):-1,true);
    if(mode==L"--probe"){
        auto probe=measure();
        probe.target_source="unknown";
        auto history=windowsHistory(timestamp()-60*day);
        console("{\"acer\":"+string(isAcer()?"true":"false")+",\"history\":"+to_string(history.size())+
                ",\"reading\":"+probe.json()+"}");
        return 0;
    }
    if(mode==L"--forecast"||mode==L"--session-forecast"){
        Store db(dataDir()/L"history.sqlite");console(db.forecasts());return 0;
    }
    if(mode==L"--status"||mode==L"--session-status"){
        Store s(dataDir()/L"history.sqlite");
        auto last=s.latest();
        console("{\"service\":"+string(serviceRunning()?"true":"false")+
            ",\"stats\":"+s.stats().json()+",\"cap\":"+to_string(s.get("cap"))+
            ",\"reading\":"+(last?last->json():"null")+"}");
        return 0;
    }
    if(mode==L"--test")return runChecks(fs::temp_directory_path());
    if(mode==L"--energy"&&args.size()==5)return energyHelper(args[2],asInt(utf8(args[3])),asInt(utf8(args[4])));
    if(mode==L"--refresh"||mode==L"--session-refresh"){requestSample();return 0;}
    return 2;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    using namespace wbm;
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX);
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return 2;
    vector<wstring> args(argv,argv+argc);
    LocalFree(argv);
    try{return run(args);}
    catch(const std::exception& e){
        console("Error: "+string(e.what()));
        if(args.size()<2||args[1].ends_with(L"-show")||args[1]==L"--tray"||args[1]==L"--session")
            MessageBoxW(nullptr,wide(e.what()).c_str(),displayName,MB_OK|MB_ICONERROR);
        return 1;
    }
}
