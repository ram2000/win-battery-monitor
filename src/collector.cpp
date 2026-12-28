#include "monitor.h"
namespace wbm {
namespace {
bool nearLimit(const Row& r){return r.pct>=78&&r.pct<=82;}
bool interrupted(const Row& r){return r.has("start")||r.has("resume")||r.has("gap");}
}
Collector::Collector(Store& s,bool ac):store(s),acer(ac){
    revision=store.get("revision");
    previous=store.latest();
    evidence();
}
void Collector::evidence(){
    historical=0;lastEvidence=0;plateauSince=0;settleUntil=0;lowSince=0;
    if(!acer)return;
    const auto since=timestamp()-60*day;
    // One occasion can contain both a stationary plateau and an unplug event.
    // Count it once, and discard older observations after a contradictory high charge.
    auto candidates=store.list("WHERE events<>'' AND ts>="+to_string(since)+
        " AND (pct>82 OR events LIKE '%ac_off%' OR events LIKE '%plateau%') ORDER BY ts DESC,id DESC LIMIT 200");
    i64 prior=0;
    for(const auto& r:candidates){
        if(r.pct>82)break;
        if(!nearLimit(r)||(!r.has("ac_off")&&!r.has("plateau")))continue;
        if(prior&&prior-r.until<6*hour)continue;
        if(!lastEvidence)lastEvidence=r.until;
        prior=r.until;
        if(++historical>=3)break;
    }
}
void Collector::target(Row& r,const std::optional<Row>& prior){
    capSetting=store.get("cap");
    if(acer){
        if(r.pct>82&&historical){
            historical=0;lastEvidence=0;
            r.mark("cap_reset");
        }
        if(lastEvidence && r.ts-lastEvidence>60*day)evidence();
        if(r.state=="plugged"&&nearLimit(r)&&!interrupted(r)){
            if(!plateauSince&&prior&&prior->state=="charging")plateauSince=r.ts;
            if(plateauSince>0&&r.ts-plateauSince>=8*minute){
                r.mark("plateau");plateauSince=-1;
            }
        }else plateauSince=0;
        if(nearLimit(r)&&(r.has("ac_off")||r.has("plateau"))&&r.ts-lastEvidence>=6*hour){
            historical=std::min(3,historical+1);lastEvidence=r.ts;
        }
    }
    if(capSetting>0){
        if(r.pct>capSetting+2){r.target_source="conflict";r.target=-1;}
        else{r.target=capSetting;r.target_source="user";}
    }else if(acer&&historical>=3&&r.pct<=82){
        r.target=80;r.target_source="inferred";
    }else r.target_source="unknown";
    if(prior&&(prior->target!=r.target||prior->target_source!=r.target_source))
        r.mark(r.target_source=="conflict"?"cap_conflict":"target_change");
    if(r.ac==1&&r.target>0&&r.pct>=r.target-1&&r.state=="plugged"&&
       (!prior||prior->state!="plugged"||prior->target!=r.target||prior->pct<r.target-1||interrupted(r)))
        r.mark(!prior||interrupted(r)||prior->state=="plugged"?"target_observed":"target_reached");
}
void Collector::estimate(Row& r){
    if(interrupted(r)){settleUntil=0;lowSince=0;}
    const bool switched=r.has("ac_on")||r.has("ac_off")||r.has("charge_start")||r.has("discharge_start");
    if(switched){settleUntil=r.ts+15000;lowSince=0;}
    // Some controllers continue to set the charging bit at a stable cap.
    // Preserve the raw direction and only label two or more near-idle observations.
    const bool atLimit=r.state=="charging"&&r.ac==1&&r.target>0&&r.pct>=r.target&&
        r.pct<=r.target+1&&r.remaining_mwh>0&&r.full_mwh>0;
    const bool slow=atLimit&&r.rate_mw>=0&&r.rate_mw<=300;
    if(!slow||(previous&&previous->target!=r.target))lowSince=0;
    if(slow&&(!lowSince||std::abs(r.remaining_mwh-lowEnergy)>std::max<i64>(20,r.full_mwh/1000))){
        lowSince=r.ts;lowEnergy=r.remaining_mwh;
    }
    if(r.state!="charging"&&r.state!="discharging")return;
    if(r.ts<settleUntil){
        r.eta_min=-1;r.eta_source="settling";return;
    }
    if(atLimit){
        r.eta_min=-1;
        r.eta_source=(slow&&r.ts-lowSince>=2*minute)?"stable_target":"near_target";
        if(r.eta_source=="stable_target"&&(!previous||previous->eta_source!="stable_target"))
            r.mark("stable_target");
        return;
    }
    if(r.remaining_mwh<0||r.rate_mw<=0||r.rate_mw>500000)return;
    i64 delta=r.remaining_mwh;
    if(r.state=="charging"){
        if(r.full_mwh<=0||r.target_source=="conflict")return;
        delta=std::llround(r.full_mwh*(r.target>0?r.target:100)/100.0)-r.remaining_mwh;
    }
    if(delta<=0)return;
    double sum=double(r.rate_mw);int n=1;
    if(!interrupted(r)){
        auto recent=store.list("WHERE ts>="+to_string(std::max<i64>(0,r.ts-10*minute))+
                               " AND until<"+to_string(r.ts)+" ORDER BY ts DESC,id DESC LIMIT 8");
        for(const auto& prev:recent){
            if(prev.origin!="monitor"||prev.state!=r.state||prev.ac!=r.ac||!prev.sameProfile(r)||
               prev.rate_mw<=0||prev.rate_mw>500000||prev.resolution>0||prev.has("suspend")||prev.has("stop")||
               prev.eta_source=="settling"||prev.eta_source=="near_target"||prev.eta_source=="stable_target"||
               prev.has("ac_on")||prev.has("ac_off")||prev.has("charge_start")||prev.has("discharge_start"))break;
            sum+=prev.rate_mw;++n;
            if(interrupted(prev))break;
        }
    }
    double mins=60.0*delta/(sum/n);
    if(mins>0&&mins<7*24*60){
        r.eta_min=std::max<i64>(1,std::llround(mins));
        r.eta_source=n>=2?"rolling":"instant";
    }
}
bool Collector::record(Row r,string cause,bool force){
    if(store.get("revision")!=revision){
        revision=store.get("revision");
        previous=store.latest();evidence();
    }
    const auto& p=previous;
    r.mark(cause);
    if(!p && cause.empty())r.mark("first_observation");
    if(p){
        const auto dt=r.ts-p->until;
        if(dt>16*minute||dt<0||p->has("suspend")||p->has("stop")||r.has("resume")||r.has("start"))
            r.mark("gap");
        if(!interrupted(r)){
            if(p->ac>=0&&r.ac>=0&&p->ac!=r.ac)r.mark(r.ac?"ac_on":"ac_off");
            if(p->state!="unknown"&&r.state!="unknown"&&p->state!=r.state){
                if(p->state=="charging")r.mark("charge_stop");
                if(r.state=="charging")r.mark("charge_start");
                if(r.state=="discharging")r.mark("discharge_start");
                if(r.state=="plugged")r.mark("plugged");
            }
        }
        if(!p->sameProfile(r))r.mark("profile");
        if(p->cpu_max!=r.cpu_max||p->cpu_max_dc!=r.cpu_max_dc||p->cpu_max_ac!=r.cpu_max_ac)
            r.mark("cpu_limit");
        if(p->full_mwh!=r.full_mwh||p->design_mwh!=r.design_mwh||p->cycles!=r.cycles)r.mark("capacity");
        if(p->pct<=82&&r.pct>82&&acer)r.mark("above_80");
    }
    if(r.has("ac_on")||r.has("ac_off")){
        auto prior=store.list("WHERE origin='monitor' AND events<>'' AND ts>="+
            to_string(std::max<i64>(0,r.ts-2*minute))+" AND ts<="+to_string(r.ts)+" ORDER BY ts DESC,id DESC LIMIT 50");
        int count=1;
        for(auto& row:prior){
            if(interrupted(row)||row.has("suspend")||row.has("stop")||row.has("frequent_switches"))break;
            if(row.has("ac_on")||row.has("ac_off"))++count;
            if(count>=4){r.mark("frequent_switches");break;}
        }
    }
    target(r,p);
    if(!force&&p&&r.events.empty()&&r.ts-p->until<60*1000&&p->pct==r.pct&&r.state==p->state)return false;
    estimate(r);
    store.insert(r);previous=r;
    return true;
}
int initData(i64 cap,bool history){
    if(cap!=-1&&cap!=0&&(cap<50||cap>100))throw std::runtime_error("Ladegrenze muss zwischen 50 und 100 liegen.");
    fs::create_directories(dataDir());
    Store store(dataDir()/L"history.sqlite",true);
    if(!store.get("imported"))store.importOnce(history?windowsHistory(timestamp()-60*day):vector<Row>{});
    // Only the interactive, unprivileged initialization path runs this once.
    if(history)store.importUsage();
    if(cap>=0)store.set("cap",cap);
    return 0;
}
}
