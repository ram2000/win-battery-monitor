#include "monitor.h"
#include <shlwapi.h>
#include <xmllite.h>
#include <wrl/client.h>

namespace wbm {
namespace {
using Microsoft::WRL::ComPtr;
struct Interval { i64 begin,end,startWh,endWh,full; };
constexpr size_t maxReport=8*1024*1024;
i64 utc(const wstring& s){
    // Accept the UTC times in a Windows battery report. Local time is ambiguous at DST changes.
    if(s.size()!=20||s.back()!=L'Z')return -1;
    SYSTEMTIME t{}; FILETIME f{};
    if(swscanf_s(s.c_str(),L"%4hu-%2hu-%2huT%2hu:%2hu:%2huZ",&t.wYear,&t.wMonth,&t.wDay,
                  &t.wHour,&t.wMinute,&t.wSecond)!=6||!SystemTimeToFileTime(&t,&f))return -1;
    return i64((ULONGLONG(f.dwHighDateTime)<<32 | f.dwLowDateTime)/10000)-11644473600000LL;
}
bool readXml(const string& raw,vector<Interval>& active,vector<Interval>& drains){
    if(raw.empty()||raw.size()>maxReport)return false;
    ComPtr<IStream> input;
    input.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(raw.data()),UINT(raw.size())));
    ComPtr<IXmlReader> reader;
    if(!input||FAILED(CreateXmlReader(__uuidof(IXmlReader),reinterpret_cast<void**>(reader.GetAddressOf()),nullptr))||
       FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit))||
       FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth,32))||
       FAILED(reader->SetInput(input.Get())))return false;
    auto attr=[&](const wchar_t* name)->wstring{
        if(reader->MoveToAttributeByName(name,nullptr)!=S_OK)return {};
        const wchar_t* p=nullptr;UINT length=0;
        wstring s;
        if(reader->GetValue(&p,&length)==S_OK&&p&&length<90)s.assign(p,length);
        reader->MoveToElement();
        return s;
    };
    auto val=[&](const wchar_t* name)->i64{
        try{return asInt(utf8(attr(name)));}catch(...){return -1;}
    };
    XmlNodeType type;HRESULT result;
    while((result=reader->Read(&type))==S_OK){
        if(type!=XmlNodeType_Element)continue;
        const wchar_t* tag=nullptr;
        if(FAILED(reader->GetLocalName(&tag,nullptr)))continue;
        if(wcscmp(tag,L"UsageEntry")==0){
            if(attr(L"Ac")!=L"0"||attr(L"EntryType")!=L"Active")continue;
            i64 start=utc(attr(L"Timestamp")),elapsed=val(L"Duration")/10000;
            i64 wh=val(L"ChargeCapacity"),used=val(L"Discharge"),full=val(L"FullChargeCapacity");
            if(start<0||elapsed<5*minute||elapsed>2*day||full<=0||full>1000000||wh>full||used<=0||wh<used)continue;
            active.push_back({start,start+elapsed,wh,wh-used,full});
        }else if(wcscmp(tag,L"Drain")==0){
            i64 a=utc(attr(L"StartTimestamp")),b=utc(attr(L"EndTimestamp"));
            i64 f=val(L"StartFullChargeCapacity"),first=val(L"StartChargeCapacity"),last=val(L"EndChargeCapacity");
            if(a<0||b<=a||f<=0||f>1000000||f!=val(L"EndFullChargeCapacity")||first>f||last<0||last>first)continue;
            drains.push_back({a,b,first,last,f});
        }
        if(active.size()+drains.size()>25000)return false;
    }
    return result==S_FALSE;
}
string nameOf(const string& key){
    if(key.starts_with("{381b4222-"))return "Ausbalanciert";
    if(key.starts_with("{8c5e7fda-"))return "Höchstleistung";
    if(key.starts_with("{a1841308-"))return "Energiesparmodus";
    if(key.starts_with("{e9a42b02-"))return "Ultimative Leistung";
    return key.empty()?"":"Benutzerdefinierter Plan";
}
struct Cleanup {
    fs::path file;
    ~Cleanup(){if(!file.empty())DeleteFileW(file.c_str());}
};
}
vector<Row> readWindowsSessions(const string& raw,const vector<PlanChange>& changes,i64 since,i64 before){
    vector<Interval> active,drains;
    vector<Row> out;
    if(!readXml(raw,active,drains)||!std::is_sorted(changes.begin(),changes.end(),
        [](auto& a,auto& b){return a.ts<b.ts;}))return out;
    auto byTime=[](const Interval& a,const Interval& b){return a.begin<b.begin;};
    std::sort(active.begin(),active.end(),byTime);
    std::sort(drains.begin(),drains.end(),byTime);
    auto scheme=[&](const Interval& item,string& plan){
        auto next=std::upper_bound(changes.begin(),changes.end(),item.begin,[](i64 t,const PlanChange& c){return t<c.ts;});
        if(next!=changes.end()&&next->ts<item.end)return false; // no time-based allocation of an energy delta
        const string left=next==changes.begin()?"":std::prev(next)->newId;
        const string right=next==changes.end()?"":next->oldId;
        if(!left.empty()&&!right.empty()&&left!=right)return false;
        plan=left.empty()?right:left;
        return true;
    };
    auto append=[&](const Interval& part,const string& plan){
        const i64 dt=part.end-part.begin;
        if(dt<5*minute||part.begin<since||part.end>before||(!out.empty()&&out.back().until>part.begin))return;
        const double mw=double(part.startWh-part.endWh)*hour/dt;
        if(mw<200||mw>300000)return;
        Row row(part.begin);row.until=part.end;row.origin="windows_usage";row.state="discharging";
        row.ac=0;row.charging=0;row.discharging=1;row.plan_id=plan;row.plan=nameOf(plan);
        row.full_mwh=part.full;row.remaining_mwh=part.endWh;row.rate_mw=std::llround(mw);
        row.high_pct=row.first_pct=std::llround(part.startWh*100.0/part.full);
        row.pct=row.low_pct=std::llround(part.endWh*100.0/part.full);
        out.push_back(row);
    };
    for(const Interval& block:active){
        if(block.begin<since||block.end>before)continue;
        string plan;
        if(scheme(block,plan)){append(block,plan);continue;}
        // A plan changed inside this active interval. Only keep sub-intervals with
        // their own start and end readings, never apportion total energy by time.
        std::optional<Interval> run;
        string current;
        auto finish=[&]{if(run)append(*run,current);run.reset();};
        auto first=std::lower_bound(drains.begin(),drains.end(),block.begin,
            [](const Interval& item,i64 ts){return item.begin<ts;});
        for(auto it=first;it!=drains.end()&&it->begin<block.end;++it){
            if(it->end>block.end+1000||it->full!=block.full||!scheme(*it,plan)){finish();continue;}
            if(run&&(current!=plan||run->end!=it->begin||run->endWh!=it->startWh))finish();
            if(run){run->end=it->end;run->endWh=it->endWh;}
            else{run=*it;current=plan;}
        }
        finish();
    }
    return out;
}

vector<Row> historicalUsage(i64 since,i64 before){
    // Invoked at setup, never in the service, at login or on a periodic timer.
    GUID id{};
    if(FAILED(CoCreateGuid(&id)))return {};
    wchar_t suffix[50]{};
    StringFromGUID2(id,suffix,50);
    auto root=known(FOLDERID_LocalAppData)/L"WinBatteryMonitor";
    fs::create_directories(root);
    Cleanup cleanup{root/(wstring(L"usage-")+suffix+L".xml")};
    const auto exe=known(FOLDERID_System)/L"powercfg.exe";
    auto line=L"\""+exe.wstring()+L"\" /batteryreport /duration 14 /output \""+cleanup.file.wstring()+L"\" /xml";
    STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,
                       root.c_str(),&start,&pi))return {};
    Handle process(pi.hProcess),thread(pi.hThread);
    if(WaitForSingleObject(process.h,14000)!=WAIT_OBJECT_0){
        TerminateProcess(process.h,ERROR_TIMEOUT);WaitForSingleObject(process.h,1500);return {};
    }
    DWORD code=0;
    if(!GetExitCodeProcess(process.h,&code)||code||!fs::exists(cleanup.file))return {};
    auto bytes=fs::file_size(cleanup.file);
    if(bytes==0||bytes>maxReport)return {};
    string xml(size_t(bytes),'\0');
    std::ifstream input(cleanup.file,std::ios::binary);
    if(!input.read(xml.data(),std::streamsize(bytes)))return {};
    input.close();
    return readWindowsSessions(xml,planChanges(),since,before);
}

void Store::importUsage(){
    if(get("usage_import_v1"))return;
    i64 now=timestamp(),before=scalar("SELECT MIN(ts) FROM readings WHERE origin='monitor'");
    if(before<0)before=now;
    // Do not refill an empty or shortened history after the user cleared it.
    i64 oldest=scalar("SELECT MIN(ts) FROM readings");
    i64 since=std::max(now-14*day,oldest);
    vector<Row> sessions;
    if((oldest>=0||!get("revision"))&&before-since>=5*minute){
        try{sessions=historicalUsage(since,before);}catch(const std::exception&){}
    }
    transaction([&]{
        if(get("usage_import_v1"))return;
        for(const auto& row:sessions)insert(row);
        set("usage_import_v1",1);
    });
}
}
