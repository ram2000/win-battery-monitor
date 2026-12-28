#include "monitor.h"
#include <tlhelp32.h>
#include <sddl.h>
#include <aclapi.h>
#include <oleauto.h>
#include <cwctype>

namespace wbm {
namespace {
constexpr DWORD channelBytes=65536;
constexpr wchar_t prefix[]=L"Local\\WinBatteryMonitor.Energy.";
struct View {
    char* data;
    explicit View(HANDLE mapping):data(static_cast<char*>(MapViewOfFile(mapping,FILE_MAP_WRITE|FILE_MAP_READ,0,0,channelBytes))){}
    ~View(){if(data)UnmapViewOfFile(data);}
};
wstring sidOf(HANDLE process){
    HANDLE token=nullptr;
    if(!OpenProcessToken(process,TOKEN_QUERY,&token))return {};
    Handle guard(token);
    DWORD n=0;
    GetTokenInformation(token,TokenUser,nullptr,0,&n);
    if(!n||n>65536)return {};
    vector<BYTE> buf(n);
    if(!GetTokenInformation(token,TokenUser,buf.data(),n,&n))return {};
    auto u=reinterpret_cast<TOKEN_USER*>(buf.data());
    wchar_t* val=nullptr;
    if(!ConvertSidToStringSidW(u->User.Sid,&val))return {};
    wstring result(val);LocalFree(val);return result;
}
bool ownerMatches(HANDLE h,const wstring& who){
    PSID sid=nullptr;
    PSECURITY_DESCRIPTOR sd=nullptr;
    if(GetSecurityInfo(h,SE_KERNEL_OBJECT,OWNER_SECURITY_INFORMATION,&sid,nullptr,nullptr,nullptr,&sd)!=ERROR_SUCCESS)
        return false;
    wchar_t* raw=nullptr;
    bool ok=sid&&ConvertSidToStringSidW(sid,&raw)&&who==raw;
    if(raw)LocalFree(raw);
    LocalFree(sd);return ok;
}
i64 ticks(FILETIME t){return i64(t.dwHighDateTime)*4294967296LL+t.dwLowDateTime;}
struct Cpu {i64 start,used;string app;};
std::map<DWORD,Cpu> cpuTimes(){
    std::map<DWORD,Cpu> values;
    DWORD current=0;
    auto who=sidOf(GetCurrentProcess());
    if(who.empty()||!ProcessIdToSessionId(GetCurrentProcessId(),&current))return values;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    if(!snapshot.valid())throw std::runtime_error("Prozessliste nicht verfügbar.");
    PROCESSENTRY32W e{};e.dwSize=sizeof(e);
    if(!Process32FirstW(snapshot.h,&e))return values;
    do{
        DWORD session=0;
        if(!ProcessIdToSessionId(e.th32ProcessID,&session)||session!=current)continue;
        Handle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID));
        if(!proc.valid()||sidOf(proc.h)!=who)continue;
        FILETIME a{},b{},c{},d{};
        if(!GetProcessTimes(proc.h,&a,&b,&c,&d))continue;
        values[e.th32ProcessID]={ticks(a),ticks(c)+ticks(d),utf8(e.szExeFile)};
    }while(Process32NextW(snapshot.h,&e));
    return values;
}
string ranking(const std::map<string,double>& values,double total){
    vector<std::pair<string,double>> sorted(values.begin(),values.end());
    std::sort(sorted.begin(),sorted.end(),[](auto& a,auto& b){return a.second>b.second;});
    string items="[";
    for(size_t i=0;i<sorted.size()&&i<12&&total>0;i++){
        if(i)items+=',';
        items+="{\"app\":"+quote(sorted[i].first)+",\"pct\":"+number(100.0*sorted[i].second/total,2)+"}";
    }
    return items+"]";
}
wstring guid(){
    GUID g{};
    if(FAILED(CoCreateGuid(&g)))throw std::runtime_error("Keine Sitzungskennung verfügbar.");
    wchar_t buf[48]{};StringFromGUID2(g,buf,48);return buf;
}
wstring lower(wstring v){
    std::transform(v.begin(),v.end(),v.begin(),[](wchar_t c){return wchar_t(towlower(c));});return v;
}
wstring trim(const wstring& v){
    auto start=v.find_first_not_of(L"\t\r\n \ufeff");
    if(start==wstring::npos)return {};
    return v.substr(start,v.find_last_not_of(L"\t\r\n ")-start+1);
}
vector<wstring> csv(const wstring& line,wchar_t sep){
    vector<wstring> out;wstring v;
    bool inside=false;
    for(size_t i=0;i<line.size();++i){
        auto c=line[i];
        if(c==L'"'){
            if(inside&&i+1<line.size()&&line[i+1]==L'"'){v+=L'"';i++;}
            else inside=!inside;
        }else if(!inside&&c==sep){out.push_back(trim(v));v.clear();}
        else v+=c;
    }
    out.push_back(trim(v));return out;
}
i64 parseDate(const wstring& v){
    if(v.empty())return -1;
    if(v.size()>11&&v.find_first_not_of(L"0123456789")==wstring::npos){
        try{
            auto stamp=asInt(utf8(v));
            if(stamp>116444736000000000LL)return stamp/10000-11644473600000LL;
            if(stamp<32503680000000LL)return stamp;
        }catch(...){}
        return -1;
    }
    int y=0,m=0,d=0,h=0,n=0,s=0;
    SYSTEMTIME local{};
    if(swscanf_s(v.c_str(),L"%d-%d-%dT%d:%d:%d",&y,&m,&d,&h,&n,&s)==6||
       swscanf_s(v.c_str(),L"%d-%d-%d %d:%d:%d",&y,&m,&d,&h,&n,&s)==6){
        local.wYear=WORD(y);local.wMonth=WORD(m);local.wDay=WORD(d);
        local.wHour=WORD(h);local.wMinute=WORD(n);local.wSecond=WORD(s);
    }else{
        DATE date=0;
        wstring copy=v;
        if(FAILED(VarDateFromStr(copy.data(),LOCALE_USER_DEFAULT,0,&date))&&
           FAILED(VarDateFromStr(copy.data(),0x409,0,&date)))return -1;
        if(!VariantTimeToSystemTime(date,&local))return -1;
    }
    SYSTEMTIME utc{};
    if(v.back()==L'Z'||v.back()==L'z')utc=local;
    else if(!TzSpecificLocalTimeToSystemTime(nullptr,&local,&utc))return -1;
    FILETIME t{};
    if(!SystemTimeToFileTime(&utc,&t))return -1;
    return ticks(t)/10000-11644473600000LL;
}
string baseApp(wstring value){
    auto pos=value.find_last_of(L"\\/");
    if(pos!=wstring::npos)value=value.substr(pos+1);
    auto exe=lower(value).find(L".exe");
    if(exe!=wstring::npos)value.resize(exe+4);
    if(value.empty()||value.size()>150||value.find_first_of(L":@\\/\r\n")!=wstring::npos||
       value.find(L"S-1-")!=wstring::npos)return {};
    return utf8(value);
}
wstring textFile(const fs::path& file){
    auto size=fs::file_size(file);
    if(!size||size>128*1024*1024)throw std::runtime_error("Energiebericht fehlt oder ist zu groß.");
    std::ifstream in(file,std::ios::binary);
    string bytes(size_t(size),'\0');
    if(!in.read(bytes.data(),std::streamsize(size)))throw std::runtime_error("Energiebericht nicht lesbar.");
    if((size%2)==0&&size>=2&&((BYTE(bytes[0])==255&&BYTE(bytes[1])==254)||bytes[1]==0)){
        wstring out(size_t(size/2),L'\0');memcpy(out.data(),bytes.data(),size_t(size));return out;
    }
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(size),nullptr,0)){
        int n=MultiByteToWideChar(CP_ACP,0,bytes.data(),int(size),nullptr,0);
        wstring out(n,L'\0');
        MultiByteToWideChar(CP_ACP,0,bytes.data(),int(size),out.data(),n);return out;
    }
    return wide(bytes);
}
}
string cpuCheck(unsigned seconds,const std::function<bool()>& cancelled){
    if(seconds!=15&&seconds!=30&&seconds!=60)throw std::runtime_error("Ungültige Messdauer.");
    auto begin=timestamp();auto a=cpuTimes();
    const auto start=GetTickCount64();
    while(GetTickCount64()-start<seconds*1000){
        if(cancelled())throw std::runtime_error("Messung abgebrochen.");
        Sleep(200);
    }
    auto b=cpuTimes();auto end=timestamp();
    auto elapsed=GetTickCount64()-start;
    if(!elapsed||elapsed>seconds*1000+5000)throw std::runtime_error("Durch eine Pause unterbrochen. Bitte neu messen.");
    std::map<string,double> totals;
    for(auto& [id,p]:b){
        auto found=a.find(id);
        if(found==a.end()||found->second.start!=p.start||p.used<=found->second.used)continue;
        totals[p.app]+=double(p.used-found->second.used)/10000.0;
    }
    const double capacity=double(elapsed)*std::max<DWORD>(1,GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    return "{\"kind\":\"cpu\",\"from\":"+to_string(begin)+",\"to\":"+to_string(end)+
        ",\"unit\":\"percent of logical CPU time\",\"items\":"+ranking(totals,capacity)+"}";
}
string parseEnergy(const wstring& raw,const wstring& who,i64 from,i64 to){
    if(who.empty())throw std::runtime_error("Benutzerkonto nicht ermittelbar.");
    size_t cursor=0;
    auto line=[&]{
        size_t stop=raw.find(L'\n',cursor);
        auto part=raw.substr(cursor,stop-cursor);cursor=stop==wstring::npos?raw.size():stop+1;
        return trim(part);
    };
    wstring header;
    while(cursor<raw.size()&&header.empty())header=line();
    wchar_t sep=header.find(L'\t')!=wstring::npos?L'\t':header.find(L';')!=wstring::npos?L';':L',';
    auto names=csv(header,sep);
    for(auto& k:names){
        k=lower(k);
        std::erase_if(k,[](wchar_t c){return !iswalnum(c);});
    }
    auto col=[&](std::initializer_list<wstring> fields){
        for(const auto& key:fields)
            for(size_t i=0;i<names.size();i++)if(names[i]==key)return i;
        return names.size();
    };
    auto app=col({L"appid",L"applicationid",L"appname",L"application",L"app"});
    auto sid=col({L"userid",L"usersid",L"sid",L"user"});
    auto time=col({L"timestamp",L"time",L"eventtimestamp",L"starttime",L"datetime"});
    auto energy=col({L"totalenergy",L"totalenergyconsumption",L"energy",L"totalenergymwh",L"totalenergymj"});
    auto battery=col({L"onbattery",L"isbattery",L"isonbattery",L"battery"});
    auto highest=std::max({app,sid,time,energy,battery});
    if(highest>=names.size())throw std::runtime_error("Unbekanntes Windows-Berichtsformat. Bitte die Windows-Akkunutzung öffnen.");
    i64 first=-1,last=-1,matched=0;double sum=0;
    std::map<string,double> totals;
    while(cursor<raw.size()){
        auto fields=csv(line(),sep);
        if(fields.size()<=highest||fields[sid]!=who)continue;
        auto flag=lower(fields[battery]);
        if(flag!=L"1"&&flag!=L"true"&&flag!=L"yes"&&flag!=L"wahr")continue;
        i64 t=parseDate(fields[time]);if(t<from||t>=to)continue;
        auto appName=baseApp(fields[app]);if(appName.empty())continue;
        auto val=fields[energy];std::replace(val.begin(),val.end(),L',',L'.');
        wchar_t* after=nullptr;
        double amount=wcstod(val.c_str(),&after);
        if(!after||*after||!std::isfinite(amount)||amount<=0||amount>1.e18)continue;
        totals[appName]+=amount;sum+=amount;++matched;
        if(first<0||t<first)first=t;
        if(t>last)last=t;
    }
    return "{\"kind\":\"windows\",\"from\":"+to_string(from)+",\"to\":"+to_string(to)+
           ",\"first\":"+(first<0?"null":to_string(first))+",\"last\":"+(last<0?"null":to_string(last))+
           ",\"count\":"+to_string(matched)+",\"unit\":\"percent of matching Windows on-battery estimates for this user\""+
           ",\"items\":"+ranking(totals,sum)+"}";
}

// The normal service never starts powercfg. A user action requests a one-shot
// elevated export. The only data returned is a filtered, path-free ranking.
int energyHelper(const wstring& channel,i64 from,i64 to){
    GUID id{};
    if(channel.size()!=38||FAILED(CLSIDFromString(channel.c_str(),&id))||
       from<0||to<=from||to-from>32*day)return 2;
    wchar_t validated[48]{};StringFromGUID2(id,validated,48);
    if(channel!=validated)return 2;
    auto who=sidOf(GetCurrentProcess());
    Handle mapping(OpenFileMappingW(FILE_MAP_WRITE|FILE_MAP_READ|READ_CONTROL,FALSE,(wstring(prefix)+channel).c_str()));
    if(!mapping.valid()||who.empty()||!ownerMatches(mapping.h,who))return 3;
    View target(mapping.h);if(!target.data)return 3;
    auto scratch=known(FOLDERID_ProgramData)/(L"WinBatteryMonitor-temp-"+guid());
    PSECURITY_DESCRIPTOR descriptor=nullptr;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)",SDDL_REVISION_1,&descriptor,nullptr))return 4;
    SECURITY_ATTRIBUTES sa{sizeof(sa),descriptor,FALSE};
    bool made=CreateDirectoryW(scratch.c_str(),&sa)!=FALSE;LocalFree(descriptor);
    if(!made)return 4;
    auto file=scratch/L"energy.csv";
    struct Cleanup{
        const fs::path& dir;const fs::path& file;
        ~Cleanup(){DeleteFileW(file.c_str());RemoveDirectoryW(dir.c_str());}
    } cleanup{scratch,file};
    try {
        auto program=known(FOLDERID_System)/L"powercfg.exe";
        wstring args=L"\""+program.wstring()+L"\" /srumutil /output \""+file.wstring()+L"\" /csv";
        STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION pi{};
        if(!CreateProcessW(program.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                           nullptr,program.parent_path().c_str(),&start,&pi))return 5;
        Handle process(pi.hProcess),thread(pi.hThread);
        if(WaitForSingleObject(process.h,90000)!=WAIT_OBJECT_0){
            TerminateProcess(process.h,ERROR_TIMEOUT);WaitForSingleObject(process.h,3000);return 5;
        }
        DWORD code=0;
        if(!GetExitCodeProcess(process.h,&code)||code||!fs::exists(file))return 5;
        string data=parseEnergy(textFile(file),who,from,to);
        if(data.size()>=channelBytes)return 6;
        memcpy(target.data,data.c_str(),data.size()+1);
        return 0;
    }catch(...){return 6;}
}
string systemUsage(i64 from,i64 to){
    if(from<0||to<=from||to-from>32*day)throw std::runtime_error("Bitte höchstens 31 Tage auswählen.");
    auto channel=guid();auto path=exePath();
    Handle mapping(CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,channelBytes,(wstring(prefix)+channel).c_str()));
    if(!mapping.valid()||GetLastError()==ERROR_ALREADY_EXISTS)throw std::runtime_error("Keine freie Diagnosesitzung.");
    View view(mapping.h);if(!view.data)throw std::runtime_error("Diagnose konnte nicht gestartet werden.");
    wstring parameters=L"--energy "+channel+L" "+std::to_wstring(from)+L" "+std::to_wstring(to);
    auto dir=known(FOLDERID_System);
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    info.lpVerb=L"runas";info.lpFile=path.c_str();info.lpParameters=parameters.c_str();
    info.lpDirectory=dir.c_str();info.nShow=SW_HIDE;
    if(!ShellExecuteExW(&info)||!info.hProcess)
        throw std::runtime_error("Windows-Bericht nicht freigegeben. Du kannst die Akkunutzung direkt in Windows ansehen.");
    Handle process(info.hProcess);
    DWORD code=0;
    if(WaitForSingleObject(process.h,112000)!=WAIT_OBJECT_0||!GetExitCodeProcess(process.h,&code))
        throw std::runtime_error("Windows antwortet nicht rechtzeitig.");
    if(code==3)throw std::runtime_error("Für diese Auswertung ist dasselbe Windows-Konto erforderlich.");
    if(code==6)throw std::runtime_error("Dieses Berichtsformat lässt sich nicht sicher zuordnen. Bitte die Windows-Akkunutzung öffnen.");
    if(code||view.data[0]!='{')throw std::runtime_error("Kein auswertbarer Energiebericht. Bitte die Windows-Akkunutzung öffnen.");
    return string(view.data,strnlen_s(view.data,channelBytes-1));
}
}
