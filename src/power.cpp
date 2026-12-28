#include "monitor.h"
#include <initguid.h>
#include <winioctl.h>
#include <poclass.h>
#include <setupapi.h>
#include <powrprof.h>
#include <powersetting.h>
#include <winevt.h>

namespace wbm {
namespace {
struct DeviceList {
    HDEVINFO h=SetupDiGetClassDevsW(&GUID_DEVICE_BATTERY,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT);
    ~DeviceList(){if(h!=INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(h);}
};
struct BatteryReader {
    HANDLE handle=INVALID_HANDLE_VALUE;
    i64 nextProbe=0;
    ~BatteryReader(){reset();}
    void reset(){if(handle!=INVALID_HANDLE_VALUE) CloseHandle(handle);handle=INVALID_HANDLE_VALUE;}
    bool obtain(HANDLE h,BATTERY_INFORMATION& info,BATTERY_STATUS& status){
        DWORD bytes=0,wait=0,tag=0;
        if(!DeviceIoControl(h,IOCTL_BATTERY_QUERY_TAG,&wait,sizeof(wait),&tag,sizeof(tag),&bytes,nullptr)||!tag)
            return false;
        BATTERY_QUERY_INFORMATION q{};
        q.BatteryTag=tag;
        q.InformationLevel=BatteryInformation;
        if(!DeviceIoControl(h,IOCTL_BATTERY_QUERY_INFORMATION,&q,sizeof(q),&info,sizeof(info),&bytes,nullptr) ||
           bytes<sizeof(info) || !(info.Capabilities&BATTERY_SYSTEM_BATTERY))return false;
        BATTERY_WAIT_STATUS request{};
        request.BatteryTag=tag;
        return DeviceIoControl(h,IOCTL_BATTERY_QUERY_STATUS,&request,sizeof(request),&status,sizeof(status),
                               &bytes,nullptr) && bytes>=sizeof(status);
    }
    bool inspect(BATTERY_INFORMATION& info,BATTERY_STATUS& status){
        if(handle!=INVALID_HANDLE_VALUE){
            if(obtain(handle,info,status))return true;
            reset();nextProbe=0;
        }
        if(timestamp()<nextProbe)return false;
        nextProbe=timestamp()+minute;
        DeviceList devices;
        if(devices.h==INVALID_HANDLE_VALUE)return false;
        for(DWORD i=0;i<32;++i){
            SP_DEVICE_INTERFACE_DATA iface{};
            iface.cbSize=sizeof(iface);
            if(!SetupDiEnumDeviceInterfaces(devices.h,nullptr,&GUID_DEVICE_BATTERY,i,&iface))break;
            DWORD need=0;
            SetupDiGetDeviceInterfaceDetailW(devices.h,&iface,nullptr,0,&need,nullptr);
            if(need<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||need>65536)continue;
            vector<BYTE> buffer(need);
            auto detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
            detail->cbSize=sizeof(*detail);
            if(!SetupDiGetDeviceInterfaceDetailW(devices.h,&iface,detail,need,nullptr,nullptr))continue;
            handle=CreateFileW(detail->DevicePath,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                               nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(handle!=INVALID_HANDLE_VALUE && obtain(handle,info,status))return true;
            reset();
        }
        return false;
    }
};
i64 capacity(DWORD x){return x==BATTERY_UNKNOWN_CAPACITY?-1:i64(x);}
void scheme(Row& s){
    GUID* active=nullptr;
    if(PowerGetActiveScheme(nullptr,&active)!=ERROR_SUCCESS||!active)return;
    const GUID p=*active;
    LocalFree(active);
    wchar_t text[64]{};
    StringFromGUID2(p,text,64);
    s.plan_id=utf8(text);
    std::transform(s.plan_id.begin(),s.plan_id.end(),s.plan_id.begin(),[](unsigned char c){return char(tolower(c));});
    wchar_t buf[512]={};
    DWORD len=sizeof(buf)-sizeof(wchar_t);
    if(PowerReadFriendlyName(nullptr,&p,nullptr,nullptr,reinterpret_cast<PUCHAR>(buf),&len)==ERROR_SUCCESS)
        s.plan=utf8(buf);
    auto setting=[&](i64 ac,const GUID& subgroup,const GUID& id)->i64{
        if(ac<0)return -1;
        DWORD val=0;
        DWORD e=ac?PowerReadACValueIndex(nullptr,&p,&subgroup,&id,&val)
                  :PowerReadDCValueIndex(nullptr,&p,&subgroup,&id,&val);
        return e==ERROR_SUCCESS?i64(val):-1;
    };
    auto cpu=[&](const GUID& id){return setting(s.ac,GUID_PROCESSOR_SETTINGS_SUBGROUP,id);};
    s.cpu_min=cpu(GUID_PROCESSOR_THROTTLE_MINIMUM);
    s.cpu_max_ac=setting(1,GUID_PROCESSOR_SETTINGS_SUBGROUP,GUID_PROCESSOR_THROTTLE_MAXIMUM);
    s.cpu_max_dc=setting(0,GUID_PROCESSOR_SETTINGS_SUBGROUP,GUID_PROCESSOR_THROTTLE_MAXIMUM);
    s.cpu_max=s.ac<0?-1:s.ac?s.cpu_max_ac:s.cpu_max_dc;
    s.cpu_max_1=cpu(GUID_PROCESSOR_THROTTLE_MAXIMUM_1);
    s.boost=cpu(GUID_PROCESSOR_PERF_BOOST_MODE);
    s.epp=cpu(GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE);
    s.freq_mhz=cpu(GUID_PROCESSOR_FREQUENCY_LIMIT);
    s.screen_s=setting(s.ac,GUID_VIDEO_SUBGROUP,GUID_VIDEO_POWERDOWN_TIMEOUT);
    s.sleep_s=setting(s.ac,GUID_SLEEP_SUBGROUP,GUID_STANDBY_TIMEOUT);
}
struct Evt {
    EVT_HANDLE h=nullptr;
    ~Evt(){if(h)EvtClose(h);}
};
wstring field(const wstring& xml,const wstring& key){
    size_t i=xml.find(L"Name='"+key+L"'");
    if(i==wstring::npos)i=xml.find(L"Name=\""+key+L"\"");
    if(i==wstring::npos)return {};
    i=xml.find(L'>',i);
    if(i==wstring::npos)return {};
    auto j=xml.find(L'<',i);
    return xml.substr(i+1,j-i-1);
}
}
Row measure(int effectiveMode){
    static thread_local BatteryReader device;
    Row s(timestamp());
    SYSTEM_POWER_STATUS os{};
    const bool osValid=GetSystemPowerStatus(&os)!=FALSE;
    if(osValid){
        s.ac=os.ACLineStatus<=1?int(os.ACLineStatus):-1;
        if(os.BatteryLifePercent<=100)s.pct=os.BatteryLifePercent;
        s.saver=os.SystemStatusFlag==1?1:0;
        if(os.BatteryFlag!=255&&!(os.BatteryFlag&128)){
            s.charging=(os.BatteryFlag&8)?1:0;
            if(s.ac==0 && !s.charging)s.discharging=1;
        }
    }
    BATTERY_INFORMATION info{};
    BATTERY_STATUS b{};
    if(device.inspect(info,b)){
        bool absolute=!(info.Capabilities&BATTERY_CAPACITY_RELATIVE);
        s.ac=(b.PowerState&BATTERY_POWER_ON_LINE)?1:0;
        s.charging=(b.PowerState&BATTERY_CHARGING)?1:0;
        s.discharging=(b.PowerState&BATTERY_DISCHARGING)?1:0;
        if(info.CycleCount && info.CycleCount!=MAXDWORD)s.cycles=info.CycleCount;
        if(b.Voltage && b.Voltage!=BATTERY_UNKNOWN_VOLTAGE)s.voltage_mv=b.Voltage;
        if(absolute){
            s.full_mwh=capacity(info.FullChargedCapacity);
            s.design_mwh=capacity(info.DesignedCapacity);
            s.remaining_mwh=capacity(b.Capacity);
            if(s.full_mwh==0)s.full_mwh=-1;
            if(s.design_mwh==0)s.design_mwh=-1;
            if(static_cast<ULONG>(b.Rate)!=BATTERY_UNKNOWN_RATE)s.rate_mw=std::abs(i64(b.Rate));
        }
        if(capacity(b.Capacity)>=0 && capacity(info.FullChargedCapacity)>0)
            s.pct=std::clamp<i64>(std::llround(100.0*b.Capacity/info.FullChargedCapacity),0,100);
    }else{
        SYSTEM_BATTERY_STATE state{};
        if(CallNtPowerInformation(SystemBatteryState,nullptr,0,&state,sizeof(state))==0&&state.BatteryPresent){
            s.ac=state.AcOnLine?1:0;
            s.charging=state.Charging?1:0;
            s.discharging=state.Discharging?1:0;
            s.remaining_mwh=capacity(state.RemainingCapacity);
            s.full_mwh=state.MaxCapacity?capacity(state.MaxCapacity):-1;
            if(state.Rate!=0x80000000u && state.Rate!=MAXDWORD)
                s.rate_mw=std::abs(i64(static_cast<LONG>(state.Rate)));
        }
    }
    if(s.pct<0&&s.remaining_mwh<0)s.state="unknown";
    else if(s.charging==1)s.state="charging";
    else if(s.discharging==1)s.state="discharging";
    else if(s.ac==1)s.state="plugged";
    else s.state="idle";
    if(osValid&&s.state=="discharging"&&os.BatteryLifeTime!=MAXDWORD&&os.BatteryLifeTime>0&&os.BatteryLifeTime<7*86400){
        s.eta_min=(os.BatteryLifeTime+30)/60;
        s.eta_source="windows";
    }
    s.effective_mode=effectiveMode;
    scheme(s);s.point();
    return s;
}
vector<PlanChange> planChanges(){
    // Read only the timestamp and scheme IDs. Never collect the process name.
    vector<PlanChange> out;
    Evt query{EvtQuery(nullptr,L"System",
        L"*[System[Provider[@Name='Microsoft-Windows-UserModePowerService'] and (EventID=12) and TimeCreated[timediff(@SystemTime)<=5184000000]]]",
        EvtQueryChannelPath|EvtQueryReverseDirection)};
    if(!query.h)return out;
    LPCWSTR fields[]={L"Event/System/TimeCreated/@SystemTime",L"Event/EventData/Data[@Name='OldSchemeGuid']",
                     L"Event/EventData/Data[@Name='NewSchemeGuid']"};
    Evt context{EvtCreateRenderContext(3,fields,EvtRenderContextValues)};
    if(!context.h)return out;
    auto id=[](const EVT_VARIANT& value)->string{
        GUID guid{};
        if(value.Type==EvtVarTypeGuid && value.GuidVal)guid=*value.GuidVal;
        else if(value.Type!=EvtVarTypeString||!value.StringVal||value.StringVal[0]!=L'{'||
                FAILED(CLSIDFromString(value.StringVal,&guid)))return {};
        wchar_t buf[48]{};
        if(!StringFromGUID2(guid,buf,48))return {};
        auto text=utf8(buf);
        std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return char(tolower(c));});
        return text;
    };
    for(int count=0;count<2000;++count){
        Evt evt;
        DWORD got=0,n=0,need=0;
        if(!EvtNext(query.h,1,&evt.h,1200,0,&got)||!got)break;
        EvtRender(context.h,evt.h,EvtRenderEventValues,0,nullptr,&need,&n);
        if(!need||need>65536)continue;
        vector<BYTE> data(need);
        if(!EvtRender(context.h,evt.h,EvtRenderEventValues,need,data.data(),&need,&n)||n<3)continue;
        const auto* v=reinterpret_cast<PEVT_VARIANT>(data.data());
        if(v[0].Type!=EvtVarTypeFileTime)continue;
        i64 ts=i64(v[0].FileTimeVal/10000)-11644473600000LL;
        auto before=id(v[1]),after=id(v[2]);
        if(!before.empty()&&!after.empty()&&before!=after)out.push_back({ts,before,after});
    }
    std::reverse(out.begin(),out.end());
    return out;
}
vector<Row> windowsHistory(i64 since){
    // Only the power-source transitions. Do not copy unrelated event text or machine IDs.
    vector<Row> out;
    Evt query{EvtQuery(nullptr,L"System",
        L"*[System[Provider[@Name='Microsoft-Windows-Kernel-Power'] and (EventID=105) and TimeCreated[timediff(@SystemTime)<=5184000000]]]",
        EvtQueryChannelPath|EvtQueryReverseDirection)};
    if(!query.h)return out;
    Evt context{EvtCreateRenderContext(0,nullptr,EvtRenderContextSystem)};
    if(!context.h)return out;
    for(int count=0;count<2000;count++){
        Evt evt;
        DWORD got=0;
        if(!EvtNext(query.h,1,&evt.h,1200,0,&got)||!got)break;
        DWORD need=0,n=0;
        EvtRender(context.h,evt.h,EvtRenderEventValues,0,nullptr,&need,&n);
        if(!need||need>65536)continue;
        vector<BYTE> data(need);
        if(!EvtRender(context.h,evt.h,EvtRenderEventValues,need,data.data(),&need,&n)||n<=EvtSystemTimeCreated)continue;
        auto vals=reinterpret_cast<PEVT_VARIANT>(data.data());
        i64 ts=i64(vals[EvtSystemTimeCreated].FileTimeVal/10000)-11644473600000LL;
        if(ts<since)break;
        if(ts>timestamp())continue;
        need=0;
        EvtRender(nullptr,evt.h,EvtRenderEventXml,0,nullptr,&need,&n);
        if(!need||need>65536)continue;
        wstring xml(need/2+1,L'\0');
        if(!EvtRender(nullptr,evt.h,EvtRenderEventXml,need,xml.data(),&need,&n))continue;
        try{
            Row row(ts);
            wstring ac=field(xml,L"AcOnline");
            if(ac!=L"true"&&ac!=L"false"&&ac!=L"1"&&ac!=L"0")continue;
            row.ac=(ac==L"true"||ac==L"1")?1:0;
            row.full_mwh=asInt(utf8(field(xml,L"FullChargeCapacity")));
            row.remaining_mwh=asInt(utf8(field(xml,L"RemainingCapacity")));
            if(row.full_mwh<=0 || row.full_mwh>1000000||row.remaining_mwh<0||row.remaining_mwh>row.full_mwh*1.05)continue;
            row.pct=std::min<i64>(100,std::llround(100.0*row.remaining_mwh/row.full_mwh));
            row.events=row.ac?"ac_on":"ac_off";
            row.state="transition";row.origin="windows_105";
            row.point();
            out.push_back(row);
        }catch(const std::invalid_argument&){}catch(const std::runtime_error&){}
    }
    std::reverse(out.begin(),out.end());
    return out;
}
}
