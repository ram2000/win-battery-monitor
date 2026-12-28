#include "monitor.h"
namespace wbm {
namespace {
int assertions=0;
void check(bool yes,const string& name){
    if(!yes)throw std::runtime_error("FAIL "+name);
    ++assertions;
}
template<typename F>void expectError(F fn,const string& name){
    try{fn();}catch(const std::exception&){check(true,name);return;}
    check(false,name);
}
struct Scratch {
    fs::path path;
    explicit Scratch(const fs::path& root):path(root/(L"WinBatteryMonitor-test-"+std::to_wstring(GetCurrentProcessId())+
                    L"-"+std::to_wstring(GetTickCount64()))){
        if(!fs::create_directory(path))throw std::runtime_error("Kein Testverzeichnis.");
    }
    ~Scratch(){
        std::error_code e;
        for(auto file:{L"sample.sqlite",L"sample.sqlite-wal",L"sample.sqlite-shm",L"sample.sqlite-journal",L"check.jsonl"})
            fs::remove(path/file,e);
        fs::remove(path,e);
    }
};
auto fake(i64 t,int pct,const string& state="discharging"){
    Row r(t);
    r.pct=pct;r.full_mwh=50000;r.design_mwh=62500;r.rate_mw=10000;r.remaining_mwh=pct*500;
    r.state=state;r.ac=state=="discharging"?0:1;r.charging=state=="charging";r.discharging=state=="discharging";
    if(state=="plugged")r.rate_mw=0;
    r.cpu_max=75;r.cpu_max_ac=75;r.cpu_max_dc=75;r.cpu_min=5;
    r.plan="Private test name";r.plan_id="{private-plan-id}";
    r.point();return r;
}
void verifyCollector(const fs::path& root){
    Scratch d(root);Store db(d.path/L"sample.sqlite",true);
    i64 now=timestamp()-hour;
    vector<Row> history;
    for(int i=4;i>=1;i--){
        auto r=fake(now-i*day,i==4?94:80);r.origin="windows_105";r.events="ac_off";r.state="transition";
        history.push_back(r);
    }
    db.importOnce(history);db.importOnce(history);
    check(db.stats().rows==4,"one-time historical import");
    Collector automatic(db,true);
    auto test=fake(now,60,"charging");automatic.target(test,std::nullopt);
    check(test.target==80&&test.target_source=="inferred","recurring independent near-80 departures");
    Collector other(db,false);auto b=fake(now,60,"charging");other.target(b,std::nullopt);
    check(b.target==-1,"no brand assumption on other systems");
    auto above=fake(now,85);automatic.target(above,std::nullopt);
    check(above.target<0&&above.has("cap_reset"),"contradictory charge invalidates inference");
    db.set("cap",80);
    Collector c(db,true);
    c.record(fake(now,60,"charging"),"start",true);
    check(db.latest()->eta_min==60&&db.latest()->target_source=="user","charging ETA uses configured target");
    check(!c.record(fake(now+5000,60,"charging")),"duplicate notification");
    c.record(fake(now+minute,80,"plugged"));
    auto atLimit=*db.latest();
    check(atLimit.has("target_reached")&&atLimit.has("charge_stop")&&atLimit.ac==1,"charge stop, still online");
    check(atLimit.eta_min==-1,"no ETA at rest");
    c.record(fake(now+10*minute,80,"plugged"));
    check(db.latest()->has("plateau"),"prolonged stationary charge");
    c.record(fake(now+12*minute,80));
    check(db.latest()->has("ac_off")&&db.latest()->eta_source=="settling","delay estimate after source transition");
    auto after=fake(now+12*minute+20000,80);c.estimate(after);
    check(after.eta_min==240,"discharge uses available capacity");
    auto cpu=fake(now+14*minute,78);cpu.cpu_max=35;
    c.record(cpu);
    check(db.latest()->has("cpu_limit")&&db.latest()->has("profile"),"CPU transition");
    c.record(fake(now+16*minute,76),"suspend",true);
    c.record(fake(now+45*minute,86,"charging"),"resume",true);
    check(db.latest()->has("gap")&&!db.latest()->has("charge_start"),"no invented charging on resume");
    check(db.latest()->target_source=="conflict"&&db.latest()->eta_min==-1,"user cap conflict");
    c.record(fake(now+46*minute,80,"plugged"),"resume",true);
    check(db.latest()->has("target_observed")&&!db.latest()->has("target_reached"),"target seen after gap is not time of charge stop");
    auto unknown=fake(now,50);unknown.rate_mw=-1;c.estimate(unknown);
    check(unknown.eta_min==-1,"missing power is unknown");
    auto file=d.path/L"check.jsonl";
    db.exportData(now,now+hour,file);
    std::ifstream in(file,std::ios::binary);
    string data((std::istreambuf_iterator<char>(in)),{});
    check(data.find("Private test name")==string::npos&&data.find("private-plan-id")==string::npos,"redact custom profile");
    check(data.find("windows_105\",\"")==string::npos,"respect selected range");
    check(data.find("target_reached")!=string::npos&&data.find("\"ac\":1")!=string::npos,"export charge target");
    check(data.find("\"health_pct\":80.0")!=string::npos&&data.find("\"target\":80")!=string::npos,"health independent of cap");
    check(data.find("\"timezone\":\"UTC\"")!=string::npos&&data.find("\"apps_included\":false")!=string::npos,"export schema");
    check(std::count(data.begin(),data.end(),'\n')==9,"one JSON line per reading and header");
    check(db.snapshot(now,now+day).find("\"data\":[{")!=string::npos,"daily snapshot");
    auto deletion=db.maintain({now-1,0,true},true,4);
    check(deletion.affected==4,"remove imported events");
    db.importOnce(history);check(db.stats().rows==8,"no reimport after deletion");
}
void verifyMaintenance(const fs::path& root){
    Scratch d(root);Store db(d.path/L"sample.sqlite",true);
    i64 start=(timestamp()/day-2)*day;
    for(int i=0;i<32;++i){
        auto r=fake(start+i*minute,80-i);
        if(i==5)r.mark("charge_stop");
        if(i==10){r.mark("profile");r.mark("cpu_limit");}
        if(i>=10)r.cpu_max=60;
        if(i>=16)r.full_mwh=49000;
        if(i==16)r.mark("capacity");
        db.insert(r);
    }
    const auto cutoff=start+19*minute+59999;
    auto untouched=db.list("WHERE ts>"+to_string(cutoff)+" ORDER BY ts");
    Maintenance m{cutoff,5,false};
    auto p=db.maintain(m,false);
    check(p.affected==16&&p.written==4&&p.events==3,"preview blocks and event guards");
    check(db.stats().rows==32,"preview does not mutate");
    expectError([&]{db.maintain(m,true,p.lastId+1);},"reject stale confirmation");
    expectError([&]{db.maintain({timestamp()+day,5,true},true,p.lastId);},"reject future cutoff");
    check(db.maintain({cutoff,7,false},false).affected>0,"custom seven-minute bucket");
    expectError([&]{db.maintain({cutoff,0,false},true,p.lastId);},"avoid zero-width bucket");
    expectError([&]{db.maintain({cutoff,1441,false},true,p.lastId);},"reject oversized bucket");
    auto applied=db.maintain(m,true,p.lastId);
    check(applied.affected==p.affected&&db.stats().compacted==4,"apply matches preview");
    auto first=db.list("ORDER BY ts LIMIT 1").front();
    check(first.first_pct==80&&first.pct==76&&first.low_pct==76&&first.high_pct==80&&first.samples==5,"summary extrema");
    check(db.scalar("SELECT SUM(samples) FROM readings")==32,"summary preserves sample count");
    check(db.stats().events==3,"events survive");
    check(db.maintain(m,false).affected==0,"idempotence");
    auto remaining=db.list("WHERE ts>"+to_string(cutoff)+" ORDER BY ts");
    check(remaining.size()==untouched.size(),"newer history length");
    for(size_t i=0;i<remaining.size();i++)check(remaining[i].json()==untouched[i].json(),"newer readings untouched");
    check(db.maintain({start+2*minute,0,true},false).overlaps==1,"overlap protected");
    check(db.maintain({start+2*minute,0,true},false).affected==0,"no splitting summary");
    check(db.exportPreview(start+minute,start+3*minute).find("\"crossing\":1")!=string::npos,"export partial summary marked");
    auto count=db.stats().rows;
    expectError([&]{db.transaction([&]{db.exec("DELETE FROM readings");throw std::runtime_error("abort");});},"rollback triggered");
    check(db.stats().rows==count,"rollback complete");
    auto remove=Maintenance{start+5*minute,0,true};auto preview=db.maintain(remove,false);
    check(preview.affected==2&&preview.events==1,"delete inclusive");
    db.maintain(remove,true,preview.lastId);db.reclaim();
    check(db.stats().oldest==start+6*minute,"keep following part");
    check(db.scalar("PRAGMA auto_vacuum")==2,"incremental reclamation enabled");
    Maintenance custom{start+33*minute,7,false};
    auto customPreview=db.maintain(custom,false);
    auto customApplied=db.maintain(custom,true,customPreview.lastId);
    check(customApplied.written>0&&customApplied.written==customPreview.written&&
          db.scalar("SELECT COUNT(*) FROM readings WHERE resolution=7")==customApplied.written,"custom resolution applied");
    expectError([&]{db.exportPreview(start,start);},"reject empty range");
}
void verifyTransitions(const fs::path& root){
    Scratch d(root);Store db(d.path/L"sample.sqlite",true);db.set("cap",80);
    Collector c(db,true);
    i64 now=timestamp()-hour;
    auto first=fake(now,80,"charging");
    first.rate_mw=90;
    c.record(first,"start",true);
    check(db.latest()->eta_source=="near_target"&&db.latest()->eta_min<0,"no countdown at rounded target");
    auto stable=fake(now+2*minute,80,"charging");stable.rate_mw=95;
    c.record(stable);
    check(db.latest()->has("stable_target")&&db.latest()->charging==1&&!db.latest()->has("charge_stop"),
          "near-idle holding preserves firmware charging bit");
    for(int i=1;i<=4;i++){
        auto r=fake(now+(3*minute)+i*3000,80,i%2?"discharging":"charging");
        r.rate_mw=40;c.record(r);
        check(db.latest()->eta_min==-1&&db.latest()->eta_source=="settling","transient rate excluded");
    }
    check(db.latest()->has("frequent_switches"),"four switches in two minutes");
    auto transition=fake(now+4*minute,79);transition.rate_mw=40;c.record(transition);
    auto settled=fake(now+4*minute+20000,79);
    c.record(settled,"",true);
    check(db.latest()->eta_min==237&&db.latest()->eta_source=="instant","ignore transient in smooth estimate");
    auto next=fake(now+6*minute,78);c.record(next);
    check(db.latest()->eta_source=="rolling","new stable samples average together");
}
void verifyForecast(const fs::path& root){
    Scratch d(root);Store db(d.path/L"sample.sqlite",true);
    const i64 t=1767312000000; // 2 Jan 2026 at 00:00 UTC
    string xml=R"(<BatteryReport xmlns="http://schemas.microsoft.com/battery/2012">
      <RecentUsage>
       <UsageEntry Timestamp="2026-01-02T00:00:00Z" Duration="36000000000" Ac="0" EntryType="Active" ChargeCapacity="45000" Discharge="9000" FullChargeCapacity="50000"/>
       <UsageEntry Timestamp="2026-01-02T01:00:00Z" Duration="36000000000" Ac="1" EntryType="Active" ChargeCapacity="36000" Discharge="10000" FullChargeCapacity="50000"/>
       <UsageEntry Timestamp="2026-01-02T02:00:00Z" Duration="36000000000" Ac="0" EntryType="ConnectedStandby" ChargeCapacity="35000" Discharge="10000" FullChargeCapacity="50000"/>
      </RecentUsage>
      <EnergyDrains>
       <Drain StartTimestamp="2026-01-02T00:00:00Z" EndTimestamp="2026-01-02T00:20:00Z" StartChargeCapacity="45000" StartFullChargeCapacity="50000" EndChargeCapacity="43000" EndFullChargeCapacity="50000"/>
       <Drain StartTimestamp="2026-01-02T00:20:00Z" EndTimestamp="2026-01-02T00:40:00Z" StartChargeCapacity="43000" StartFullChargeCapacity="50000" EndChargeCapacity="40000" EndFullChargeCapacity="50000"/>
       <Drain StartTimestamp="2026-01-02T00:40:00Z" EndTimestamp="2026-01-02T01:00:00Z" StartChargeCapacity="40000" StartFullChargeCapacity="50000" EndChargeCapacity="36000" EndFullChargeCapacity="50000"/>
      </EnergyDrains>
    </BatteryReport>)";
    vector<PlanChange> change={{t+30*minute,"saver","high"}};
    auto win=readWindowsSessions(xml,change,t,t+3*hour);
    check(win.size()==2,"split active DC on measured drain boundaries only");
    check(win[0].plan_id=="saver"&&win[1].plan_id=="high"&&win[0].rate_mw==6000&&win[1].rate_mw==12000,"separate plan attribution");
    check(win[0].until==t+20*minute&&win[1].ts==t+40*minute&&win[1].cpu_max<0,"ambiguous middle, CPU not inferred");
    auto unknown=readWindowsSessions(xml,{},t,t+3*hour);
    check(unknown.size()==1&&unknown[0].plan_id.empty()&&unknown[0].rate_mw==9000,"no plan evidence gives general baseline only");
    check(readWindowsSessions(xml,change,t+minute,t+3*hour).empty(),"respect shortened history");
    check(readWindowsSessions(xml,change,t,t+minute).empty(),"no overlap with app observations");
    check(readWindowsSessions("<!DOCTYPE x><x/>",change,t,t+hour).empty(),"reject XML with DTD");
    check(readWindowsSessions("not XML",change,t,t+hour).empty(),"ignore unsupported report");
    check(readWindowsSessions(xml,{{t-1,"a","b"},{t+2*hour,"c","d"}},t,t+3*hour).empty(),"reject inconsistent plan log");
    for(auto& row:win)db.insert(row);
    auto now=fake(t+4*hour,65,"plugged");now.plan_id="high";db.insert(now);
    auto forecast=db.forecasts();
    check(forecast.find("\"mw\":6000")!=string::npos&&forecast.find("\"mw\":12000")!=string::npos,"history powers");
    check(forecast.find("\"modes\":[]")!=string::npos,"no inferred performance mode");
    check(db.snapshot(t,t+hour).find("\"data\":[]")!=string::npos,"inferred periods never drawn as readings");
    check(win[1].json(true).find("\"type\":\"usage_interval\"")!=string::npos,"export history labeled");
    Maintenance del{t+hour,0,true};
    auto preview=db.maintain(del,false);
    check(preview.affected==2,"history included in delete preview");
    db.maintain(del,true,preview.lastId);
    check(db.forecasts().find("\"mw\":6000")==string::npos,"erase invalidates cached model");
    vector<Row> sessions;
    for(int i=0;i<=6;++i){
        auto r=fake(t+i*2*minute,90-i);
        r.effective_mode=2;r.remaining_mwh=45000-i*200;
        sessions.push_back(r);
    }
    for(int i=0;i<=3;++i){
        auto r=fake(t+20*minute+i*2*minute,72-i);
        r.effective_mode=2;r.remaining_mwh=36000-i*400;
        if(!i)r.mark("gap");
        sessions.push_back(r);
    }
    auto local=forecastJson(sessions,now);
    check(local.find("\"mw\":8000")!=string::npos&&local.find("\"ms\":1080000")!=string::npos,"weight by measured duration, no bridging gaps");
    check(local.find("\"effective_mode\":2,\"cpu_max\":75")!=string::npos,"current CPU and effective mode measured");
    auto split=sessions;split[7].cpu_max=split[8].cpu_max=50;split[9].resolution=15;
    check(forecastJson(split,now).find("\"mw\":6000")!=string::npos,"skip short, compacted and changed modes");
    check(forecastJson(sessions,fake(t+31*day,90)).find("\"mw\":null")!=string::npos,"ignore old usage");
    auto off=fake(t+day,75,"charging");
    check(forecastJson({off},off).find("\"mw\":null")!=string::npos,"charging never used to estimate discharge");
}
void verifyEnergy(){
    const wstring csv=L"AppId,UserId,Timestamp,OnBattery,TotalEnergy\r\n"
       L"\"X:\\Folder, private\\first.exe\",U,2026-01-02T10:00:00Z,true,30\r\n"
       L"second.exe,U,2026-01-02T10:15:00Z,1,10\r\n"
       L"ignored.exe,other,2026-01-02T10:00:00Z,1,60\r\n"
       L"mains.exe,U,2026-01-02T10:00:00Z,0,50\r\n"
       L"old.exe,U,2025-01-02T10:00:00Z,1,50\r\n";
    auto usage=parseEnergy(csv,L"U",1767312000000,1767398400000);
    check(usage.find("first.exe")!=string::npos&&usage.find("\"pct\":75.00")!=string::npos,"energy share");
    check(usage.find("Folder")==string::npos&&usage.find("ignored")==string::npos&&usage.find("mains")==string::npos&&
          usage.find("old.exe")==string::npos,"path, account, battery, time filtering");
    expectError([]{parseEnergy(L"Unknown,Data",L"U",1,1000);},"unsupported energy report");
    check(quote("\"x<\\\n")=="\"\\\"x\\u003c\\\\\\u000a\"","JSON escaping");
    expectError([]{asInt("4 OR 1");},"strict integer parser");
}
}
int runChecks(const fs::path& root){
    assertions=0;
    verifyCollector(root);verifyMaintenance(root);verifyTransitions(root);verifyEnergy();verifyForecast(root);
    console("PASS "+to_string(assertions)+" native assertions. Synthetic data only.");
    return 0;
}
}
