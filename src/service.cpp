#include "monitor.h"
#include <powrprof.h>
#include <powersetting.h>
#include <sddl.h>

namespace wbm {
namespace {
SERVICE_STATUS_HANDLE statusHandle=nullptr;
std::atomic<int> mode{-1};
std::atomic<unsigned> flags{0};
constexpr unsigned stopping=1,suspend=2,resume=4,changed=8;
Handle wake(CreateEventW(nullptr,FALSE,FALSE,nullptr));
const wchar_t* refreshName(){
    return sessionOnly?L"Local\\WinBatteryMonitor.Refresh.v1":L"Global\\WinBatteryMonitor.Refresh.v1";
}
void report(DWORD status,DWORD error=NO_ERROR){
    SERVICE_STATUS v{};
    v.dwServiceType=SERVICE_WIN32_OWN_PROCESS;v.dwCurrentState=status;
    if(status==SERVICE_RUNNING)v.dwControlsAccepted=SERVICE_ACCEPT_STOP|SERVICE_ACCEPT_SHUTDOWN|SERVICE_ACCEPT_POWEREVENT;
    if(status==SERVICE_STOP_PENDING||status==SERVICE_START_PENDING){v.dwCheckPoint=1;v.dwWaitHint=14000;}
    v.dwWin32ExitCode=error;
    SetServiceStatus(statusHandle,&v);
}
DWORD WINAPI control(DWORD code,DWORD event,void*,void*){
    if(code==SERVICE_CONTROL_STOP||code==SERVICE_CONTROL_SHUTDOWN){
        report(SERVICE_STOP_PENDING);signalCollector(endSession);
    }else if(code==SERVICE_CONTROL_POWEREVENT){
        signalCollector(event);
    }else if(code!=SERVICE_CONTROL_INTERROGATE)return ERROR_CALL_NOT_IMPLEMENTED;
    return NO_ERROR;
}
void WINAPI modeChange(EFFECTIVE_POWER_MODE m,PVOID){
    if(mode.exchange(int(m))!=int(m))signalCollector(PBT_APMPOWERSTATUSCHANGE);
}
struct Notifications {
    vector<HPOWERNOTIFY> notifications;
    PVOID registration=nullptr;
    Notifications(){
        if(statusHandle){
            const GUID* ids[]={&GUID_ACDC_POWER_SOURCE,&GUID_BATTERY_PERCENTAGE_REMAINING,&GUID_ACTIVE_POWERSCHEME,
                &GUID_POWER_SAVING_STATUS,&GUID_PROCESSOR_THROTTLE_MAXIMUM,&GUID_PROCESSOR_THROTTLE_MINIMUM,
                &GUID_PROCESSOR_PERF_BOOST_MODE,&GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE};
            for(auto* id:ids){
                auto n=RegisterPowerSettingNotification(statusHandle,id,DEVICE_NOTIFY_SERVICE_HANDLE);
                if(n)notifications.push_back(n);
            }
        }
        if(FAILED(PowerRegisterForEffectivePowerModeNotifications(EFFECTIVE_POWER_MODE_V2,modeChange,nullptr,&registration)))
            PowerRegisterForEffectivePowerModeNotifications(EFFECTIVE_POWER_MODE_V1,modeChange,nullptr,&registration);
    }
    ~Notifications(){
        if(registration)PowerUnregisterFromEffectivePowerModeNotifications(registration);
        for(auto n:notifications)UnregisterPowerSettingNotification(n);
    }
};
HANDLE refreshEvent(){
    PSECURITY_DESCRIPTOR descriptor=nullptr;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;OW)(A;;0x00000002;;;IU)",SDDL_REVISION_1,&descriptor,nullptr))return nullptr;
    SECURITY_ATTRIBUTES sa{sizeof(sa),descriptor,FALSE};
    HANDLE result=CreateEventW(&sa,FALSE,FALSE,refreshName());
    LocalFree(descriptor);
    return result;
}
int collect(){
    Store store(dataDir()/L"history.sqlite",true);
    Notifications signals;
    Handle refresh(refreshEvent());
    HANDLE handles[]={wake.h,refresh.h};
    Collector collector(store,isAcer());
    collector.record(measure(mode.load()),"start",true);
    if(statusHandle)report(SERVICE_RUNNING);
    constexpr DWORD second=1000;
    ULONGLONG lastManual=0;
    int failures=0;
    while(true){
        const auto& prev=collector.previous;
        bool quiet=prev&&prev->ac==1&&(prev->state=="plugged"||prev->eta_source=="stable_target");
        DWORD delay=failures?30*second:prev&&prev->eta_source=="settling"?20*second:quiet?600*second:120*second;
        if(prev&&!failures){
            i64 elapsed=timestamp()-prev->until;
            if(elapsed>=0)delay=DWORD(std::max<i64>(second,i64(delay)-elapsed));
        }
        DWORD reason=WaitForMultipleObjects(refresh.valid()?2:1,handles,FALSE,delay);
        if(reason==WAIT_FAILED)throw std::runtime_error("Signalfehler.");
        bool manual=reason==WAIT_OBJECT_0+1;
        if(manual){
            auto tick=GetTickCount64();
            if(lastManual&&tick-lastManual<3000)continue;
            lastManual=tick;
        }
        unsigned event=flags.exchange(0);
        if(!(event&(stopping|suspend))&&reason!=WAIT_TIMEOUT){
            // Several notifications usually describe one change.
            WaitForSingleObject(wake.h,400);
            event|=flags.exchange(0);
        }
        bool done=(event&stopping)!=0;
        string why=done?"stop":(event&resume)?"resume":(event&suspend)?"suspend":"";
        try{
            collector.record(measure(mode.load()),why,manual||reason==WAIT_TIMEOUT||!why.empty());
            failures=0;
        }catch(const std::exception&){
            // Disk-full or busy: back off without waking the machine or filling another log.
            ++failures;
        }
        if(done)break;
    }
    return 0;
}
void WINAPI serviceMain(DWORD,wchar_t**){
    statusHandle=RegisterServiceCtrlHandlerExW(serviceName,control,nullptr);
    if(!statusHandle)return;
    report(SERVICE_START_PENDING);
    try{collect();report(SERVICE_STOPPED);}
    catch(...){report(SERVICE_STOPPED,ERROR_SERVICE_SPECIFIC_ERROR);}
}
}
void signalCollector(DWORD event){
    unsigned value=event==endSession?stopping:event==PBT_APMSUSPEND?suspend:
        (event==PBT_APMRESUMEAUTOMATIC||event==PBT_APMRESUMESUSPEND)?resume:changed;
    flags.fetch_or(value);
    SetEvent(wake.h);
}
void requestSample(){
    Handle h(OpenEventW(EVENT_MODIFY_STATE,FALSE,refreshName()));
    if(h.valid())SetEvent(h.h);
}
int startService(){
    SERVICE_TABLE_ENTRYW services[]={{const_cast<wchar_t*>(serviceName),serviceMain},{nullptr,nullptr}};
    return StartServiceCtrlDispatcherW(services)?0:int(GetLastError());
}
int sessionCollector(){
    try{return collect();}catch(...){return 1;}
}
}
