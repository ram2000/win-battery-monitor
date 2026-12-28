#include "monitor.h"
namespace wbm {
namespace {
struct Basis {
    string name,id;
    i64 mode=-1,cpu=-1,saver=-1;
    double mwh=0;
    i64 elapsed=0,local=0,windows=0,latest=0;
    vector<double> rates;
    void add(const Row& r,double delta,i64 ms,i64 last){
        mwh+=delta;elapsed+=ms;
        if(r.origin=="windows_usage")++windows;
        else{local+=ms;if(!r.plan.empty())name=r.plan;}
        latest=std::max(latest,last);
        rates.push_back(delta*hour/ms);
    }
    string json()const{
        auto value=[](i64 v){return v<0?string("null"):to_string(v);};
        auto mid=elapsed>0?std::llround(mwh*hour/elapsed):-1;
        double low=-1,high=-1;
        if(rates.size()>=4){
            auto sorted=rates;
            std::sort(sorted.begin(),sorted.end());
            auto skip=sorted.size()/5;
            low=sorted[skip];high=sorted[sorted.size()-1-skip];
        }
        return "{\"plan\":"+quote(name)+",\"plan_id\":"+quote(id)+",\"effective_mode\":"+value(mode)+
               ",\"cpu_max\":"+value(cpu)+",\"saver\":"+value(saver)+",\"mw\":"+value(mid)+
               ",\"ms\":"+to_string(elapsed)+",\"monitor_ms\":"+to_string(local)+
               ",\"windows_count\":"+to_string(windows)+",\"count\":"+to_string(rates.size())+
               ",\"last\":"+value(latest?latest:-1)+",\"lower_mw\":"+value(std::llround(low))+
               ",\"upper_mw\":"+value(std::llround(high))+"}";
    }
};
string arrayOf(const std::map<string,Basis>& groups){
    string out="[";
    for(auto& [key,base]:groups){
        if(out.size()>1)out+=",";
        out+=base.json();
    }
    return out+"]";
}
}
string forecastJson(const vector<Row>& measurements,const Row& latest){
    // Use observed energy deltas and elapsed time, not the unweighted mean of
    // instantaneous readings. Frequent notifications must not bias a profile.
    std::map<string,Basis> plans,modes;
    Basis combined;
    auto ensure=[&](const Row& row){
        auto& p=plans[row.plan_id];p.id=row.plan_id;
        if(!row.plan.empty())p.name=row.plan;
    };
    auto add=[&](const Row& row,double delta,i64 dt,i64 end){
        if(dt<5*minute||delta<=0)return;
        auto rate=delta*hour/dt;
        if(rate<200||rate>300000)return;
        combined.add(row,delta,dt,end);
        if(!row.plan_id.empty()){
            ensure(row);plans[row.plan_id].add(row,delta,dt,end);
        }
        if(row.origin=="monitor"&&(row.effective_mode>=0||row.cpu_max>=0)){
            auto key=row.plan_id+"/"+to_string(row.effective_mode)+"/"+to_string(row.cpu_max)+"/"+to_string(row.saver);
            auto& m=modes[key];
            m.id=row.plan_id;m.name=row.plan;m.mode=row.effective_mode;m.saver=row.saver;m.cpu=row.cpu_max;
            m.add(row,delta,dt,end);
        }
    };
    const Row* begin=nullptr;
    const Row* prev=nullptr;
    auto finish=[&]{
        if(begin&&prev&&prev->ts>begin->ts)
            add(*begin,double(begin->remaining_mwh-prev->remaining_mwh),prev->ts-begin->ts,prev->ts);
        begin=prev=nullptr;
    };
    const auto earliest=latest.until-30*day;
    for(const Row& r:measurements){
        if(r.ts<earliest||r.until>latest.until){finish();continue;}
        if(r.origin=="windows_usage"){
            finish();
            if(r.until>r.ts&&r.ac==0&&r.state=="discharging"&&r.rate_mw>0)
                add(r,double(r.rate_mw)*(r.until-r.ts)/hour,r.until-r.ts,r.until);
            continue;
        }
        if(r.origin!="monitor")continue;
        if(!r.plan_id.empty())ensure(r);
        if(r.resolution!=0||r.ac!=0||r.state!="discharging"||r.remaining_mwh<0||
           r.eta_source=="settling"||r.has("ac_off")||r.has("ac_on")){finish();continue;}
        if(prev&&(r.ts<=prev->ts||r.ts-prev->ts>5*minute||r.has("gap")||r.has("resume")||r.has("start")||
           !prev->sameProfile(r)||prev->full_mwh!=r.full_mwh||prev->design_mwh!=r.design_mwh||
           r.remaining_mwh>prev->remaining_mwh+20))finish();
        if(!begin)begin=&r;
        prev=&r;
        if(r.has("suspend")||r.has("stop"))finish();
    }
    finish();
    if(!latest.plan_id.empty())ensure(latest);
    return "{\"from\":"+to_string(earliest)+",\"as_of\":"+to_string(latest.until)+
        ",\"all\":"+combined.json()+",\"plans\":"+arrayOf(plans)+",\"modes\":"+arrayOf(modes)+"}";
}
string Store::forecasts(){
    const auto last=latest();
    if(!last)return "null";
    // The WebView worker refreshes once per minute. Do not rescan 30 days when only
    // navigating the calendar, or when the service has not recorded something new.
    struct Remember {fs::path location; i64 key=-1,stamp=-1,revision=-1,at=-1;string json;};
    static thread_local Remember cache;
    i64 rev=get("revision"),now=timestamp();
    if(cache.location==path&&cache.key==last->id&&cache.stamp==last->until&&cache.revision==rev&&
       now>=cache.at&&now-cache.at<15*minute)return cache.json;
    auto series=list("WHERE ts>="+to_string(last->until-30*day)+
        " AND origin IN ('monitor','windows_usage') ORDER BY ts,id");
    auto result=forecastJson(series,*last);
    cache={path,last->id,last->until,rev,now,result};
    return result;
}
}
