#include "monitor.h"
#include <iomanip>
#include <locale>

namespace wbm {
static fs::path overrideDir;
void localData(const fs::path& dir) { overrideDir=dir; }
fs::path known(const KNOWNFOLDERID& folder){
    PWSTR p=nullptr;
    if(FAILED(SHGetKnownFolderPath(folder,KF_FLAG_DEFAULT,nullptr,&p)))
        throw std::runtime_error("Windows-Ordner nicht verfügbar.");
    fs::path result(p);
    CoTaskMemFree(p);
    return result;
}
fs::path dataDir(){
    return !overrideDir.empty()?overrideDir:known(FOLDERID_ProgramData)/L"WinBatteryMonitor"/L"data";
}
fs::path exePath(){
    wchar_t file[32768]={};
    DWORD n=GetModuleFileNameW(nullptr,file,32768);
    if(!n || n>=32768) throw std::runtime_error("Programmpfad ist zu lang.");
    return fs::path(file);
}
void launch(const wstring& arguments){
    auto path=exePath();
    wstring line=L"\""+path.wstring()+L"\" "+arguments;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if(!CreateProcessW(path.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,
                       path.parent_path().c_str(),&startup,&process))
        throw std::runtime_error("Das Fenster konnte nicht geöffnet werden.");
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}
string resource(int id){
    auto r=FindResourceW(nullptr,MAKEINTRESOURCEW(id),RT_RCDATA);
    auto h=r?LoadResource(nullptr,r):nullptr;
    if(!h) throw std::runtime_error("Programmressource fehlt.");
    return string(static_cast<const char*>(LockResource(h)),SizeofResource(nullptr,r));
}
wstring wide(const string& s){
    if(s.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);
    wstring r(n,0);
    MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),r.data(),n);
    return r;
}
string utf8(const wstring& s){
    if(s.empty())return {};
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    string r(n,0);
    WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),r.data(),n,nullptr,nullptr);
    return r;
}
string quote(const string& s){
    string out="\"";
    for(unsigned char c:s){
        if(c=='\\'||c=='"'){out+='\\';out+=char(c);}
        else if(c<32 || c=='<' || c=='>' || c=='&'){
            char buf[10];
            sprintf_s(buf,"\\u%04x",unsigned(c));
            out+=buf;
        }else out+=char(c);
    }
    out+='"';return out;
}
string number(double n,int decimals){
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::fixed<<std::setprecision(decimals)<<n;
    return s.str();
}
i64 asInt(const string& data){
    i64 n=0;
    auto [p,e]=std::from_chars(data.data(),data.data()+data.size(),n);
    if(e!=std::errc{}||p!=data.data()+data.size()||data.empty())
        throw std::runtime_error("Ungültige Zahl.");
    return n;
}
vector<string> split(const string& data,char sep){
    vector<string> result;
    size_t i=0;
    while(true){
        auto j=data.find(sep,i);
        result.emplace_back(data.substr(i,j-i));
        if(j==string::npos)break;
        i=j+1;
    }
    return result;
}
string iso(i64 ms){
    if(ms<0)return {};
    time_t ts=ms/1000;
    tm t{};
    if(gmtime_s(&t,&ts))return {};
    char buf[50];
    sprintf_s(buf,"%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",t.tm_year+1900,t.tm_mon+1,t.tm_mday,
              t.tm_hour,t.tm_min,t.tm_sec,int(ms%1000));
    return buf;
}
string readSetting(const wchar_t* key,const wchar_t* name){
    wchar_t val[512]={};
    DWORD bytes=sizeof(val);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,key,name,RRF_RT_REG_SZ,nullptr,val,&bytes)!=ERROR_SUCCESS)
        return {};
    return utf8(val);
}
bool isAcer(){
    string v=readSetting(L"HARDWARE\\DESCRIPTION\\System\\BIOS",L"SystemManufacturer");
    return v.size()>=4 && _strnicmp(v.c_str(),"acer",4)==0;
}
bool serviceRunning(){
    SC_HANDLE scm=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
    if(!scm)return false;
    auto service=OpenServiceW(scm,serviceName,SERVICE_QUERY_STATUS);
    SERVICE_STATUS info{};
    bool good=service&&QueryServiceStatus(service,&info)&&info.dwCurrentState==SERVICE_RUNNING;
    if(service)CloseServiceHandle(service);
    CloseServiceHandle(scm);
    return good;
}
bool Row::sameProfile(const Row& r)const{
    return plan_id==r.plan_id && plan==r.plan && cpu_min==r.cpu_min && cpu_max==r.cpu_max &&
        cpu_max_1==r.cpu_max_1 && boost==r.boost && epp==r.epp && freq_mhz==r.freq_mhz &&
        screen_s==r.screen_s && sleep_s==r.sleep_s && saver==r.saver && effective_mode==r.effective_mode &&
        cpu_max_ac==r.cpu_max_ac && cpu_max_dc==r.cpu_max_dc;
}
static string genericPlan(const string& id){
    if(id.empty())return "";
    if(id.find("381b4222")!=string::npos)return "balanced";
    if(id.find("a1841308")!=string::npos)return "power_saver";
    if(id.find("8c5e7fda")!=string::npos)return "high_performance";
    return "custom";
}
string Row::json(bool forExport)const{
    string out="{";
    auto add=[&](const char* key,const string& value){
        if(out.size()>1)out+=',';
        out+='"';out+=key;out+="\":";out+=value;
    };
#define FIELD(name) add(#name,name<0?"null":to_string(name));
    WBM_INTS(FIELD)
#undef FIELD
#define FIELD(name) if(!forExport || (string(#name)!="plan" && string(#name)!="plan_id")) add(#name,name.empty()?"null":quote(name));
    WBM_TEXT(FIELD)
#undef FIELD
    if(forExport){
        add("type",quote(origin=="windows_usage"?"usage_interval":resolution>0?"summary":events.empty()?"sample":"event"));
        add("time_utc",quote(iso(ts)));
        add("through_utc",quote(iso(until)));
        if(!plan_id.empty())add("plan",quote(genericPlan(plan_id)));
    }
    if(full_mwh>0 && design_mwh>0)add("health_pct",number(100.0*full_mwh/design_mwh));
    return out+"}";
}
}
