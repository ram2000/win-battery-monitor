#include "monitor.h"

namespace wbm {
namespace {
#define COL(name) "," #name
const string columns=string(WBM_INTS(COL) WBM_TEXT(COL)).substr(1);
#undef COL
#define COL(name) ", " #name " INTEGER"
#define TXT(name) ", " #name " TEXT"
const string fields=WBM_INTS(COL) WBM_TEXT(TXT);
#undef TXT
#undef COL
#define PARAM(name) ",?"
const string parameters=string(WBM_INTS(PARAM) WBM_TEXT(PARAM)).substr(1);
#undef PARAM
const string insertSql="INSERT INTO readings("+columns+") VALUES("+parameters+")";
[[noreturn]] void sqlError(sqlite3* db){
    throw std::runtime_error(string("SQLite: ")+(db?sqlite3_errmsg(db):"Fehler beim Öffnen."));
}
struct Statement {
    sqlite3_stmt* q=nullptr;
    sqlite3* db;
    Statement(sqlite3* handle,const string& sql):db(handle) {
        if(sqlite3_prepare_v2(db,sql.c_str(),-1,&q,nullptr)!=SQLITE_OK)sqlError(db);
    }
    Statement(const Statement&)=delete;
    ~Statement(){sqlite3_finalize(q);}
    void reset(){if(sqlite3_reset(q)!=SQLITE_OK)sqlError(db);}
    void bind(int i,i64 v){
        int rc=v<0?sqlite3_bind_null(q,i):sqlite3_bind_int64(q,i,v);
        if(rc!=SQLITE_OK)sqlError(db);
    }
    void bind(int i,const string& s){
        if(sqlite3_bind_text(q,i,s.c_str(),int(s.size()),SQLITE_TRANSIENT)!=SQLITE_OK)sqlError(db);
    }
    bool step(){
        int rc=sqlite3_step(q);
        if(rc==SQLITE_ROW)return true;
        if(rc!=SQLITE_DONE)sqlError(db);
        return false;
    }
    i64 value(int i=0)const{
        return sqlite3_column_type(q,i)==SQLITE_NULL?-1:sqlite3_column_int64(q,i);
    }
    string str(int i)const{
        auto p=sqlite3_column_text(q,i);
        return p?reinterpret_cast<const char*>(p):"";
    }
    void write(const Row& r){
        reset();
        int i=1;
#define FIELD(name) bind(i++,r.name);
        WBM_INTS(FIELD) WBM_TEXT(FIELD)
#undef FIELD
        step();
    }
    Row read() const{
        Row r;r.id=value(0);int i=1;
#define FIELD(name) r.name=value(i++);
        WBM_INTS(FIELD)
#undef FIELD
#define FIELD(name) r.name=str(i++);
        WBM_TEXT(FIELD)
#undef FIELD
        return r;
    }
};
string jsonRows(const vector<Row>& rows){
    string out="[";
    for(auto& row:rows){if(out.size()>1)out+=',';out+=row.json();}
    return out+"]";
}
string nullable(i64 n){return n<0?"null":to_string(n);}
string range(i64 from,i64 to){
    if(from<0||to<=from||to>32503680000000LL)throw std::runtime_error("Ungültiger Zeitraum.");
    return "ts<"+to_string(to)+" AND until>="+to_string(from);
}
i64 fileBytes(const fs::path& path){
    std::error_code e;
    auto size=fs::file_size(path,e);
    return e?0:i64(size);
}
}
Store::Store(const fs::path& file,bool initialize):path(file){
    const int flags=SQLITE_OPEN_READWRITE|(initialize?SQLITE_OPEN_CREATE:0)|SQLITE_OPEN_NOMUTEX;
    auto name=utf8(path.wstring());
    try {
        if(sqlite3_open_v2(name.c_str(),&db,flags,nullptr)!=SQLITE_OK)sqlError(db);
        sqlite3_busy_timeout(db,5000);
        exec("PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY; PRAGMA cache_size=-1600;");
        const i64 schema=scalar("PRAGMA user_version");
        if(schema>1)throw std::runtime_error("Neuere Datenbankversion erkannt. Bitte Programm aktualisieren.");
        if(initialize&&schema==0){
            exec("PRAGMA auto_vacuum=INCREMENTAL; PRAGMA journal_mode=WAL;");
            transaction([&]{
                exec("CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY, v INTEGER NOT NULL);"
                     "CREATE TABLE IF NOT EXISTS readings(id INTEGER PRIMARY KEY AUTOINCREMENT"+fields+");"
                     "CREATE INDEX IF NOT EXISTS time_index ON readings(ts);"
                     "CREATE INDEX IF NOT EXISTS events_index ON readings(ts) WHERE events<>'';"
                     "CREATE INDEX IF NOT EXISTS summary_index ON readings(ts) WHERE resolution>0;"
                     "PRAGMA user_version=1;");
            });
        }else if(!schema)throw std::runtime_error("Die Aufzeichnung ist noch nicht eingerichtet.");
        exec("PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=256;");
    }catch(...){if(db)sqlite3_close(db);db=nullptr;throw;}
}
Store::~Store(){if(db)sqlite3_close(db);}
void Store::exec(const string& sql){
    if(sqlite3_exec(db,sql.c_str(),nullptr,nullptr,nullptr)!=SQLITE_OK)sqlError(db);
}
i64 Store::scalar(const string& sql){
    Statement stmt(db,sql);
    return stmt.step()?stmt.value():-1;
}
void Store::transaction(const std::function<void()>& fn){
    exec("BEGIN IMMEDIATE");
    try{fn();exec("COMMIT");}
    catch(...){sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);throw;}
}
void Store::rows(const string& clause,const std::function<void(const Row&)>& fn){
    Statement stmt(db,"SELECT id,"+columns+" FROM readings "+clause);
    while(stmt.step())fn(stmt.read());
}
vector<Row> Store::list(const string& clause){
    vector<Row> result;
    rows(clause,[&](const Row& row){result.push_back(row);});
    return result;
}
std::optional<Row> Store::latest(){
    auto v=list("WHERE origin='monitor' ORDER BY ts DESC,id DESC LIMIT 1");
    return v.empty()?std::nullopt:std::make_optional(v.front());
}
void Store::insert(const Row& row){
    Statement q(db,insertSql);q.write(row);
}
void Store::set(const string& key,i64 value){
    Statement q(db,"INSERT OR REPLACE INTO meta(k,v) VALUES(?,?)");
    q.bind(1,key);q.bind(2,value);q.step();
}
i64 Store::get(const string& key,i64 fallback){
    Statement q(db,"SELECT v FROM meta WHERE k=?");q.bind(1,key);
    return q.step()?q.value():fallback;
}
void Store::importOnce(vector<Row> history){
    transaction([&]{
        if(get("imported"))return;
        auto oldest=scalar("SELECT MIN(ts) FROM readings");
        Statement q(db,insertSql);
        for(auto& row:history)if(oldest<0||row.ts<oldest)q.write(row);
        set("imported",1);
    });
}
Stats Store::stats(){
    Stats s;
    s.rows=scalar("SELECT COUNT(*) FROM readings");
    s.events=scalar("SELECT COUNT(*) FROM readings WHERE events<>''");
    s.compacted=scalar("SELECT COUNT(*) FROM readings WHERE resolution>0");
    s.oldest=scalar("SELECT MIN(ts) FROM readings");
    s.newest=scalar("SELECT until FROM readings ORDER BY ts DESC,id DESC LIMIT 1");
    s.bytes=fileBytes(path)+fileBytes(path.wstring()+L"-wal")+fileBytes(path.wstring()+L"-shm");
    s.freeBytes=scalar("PRAGMA freelist_count")*scalar("PRAGMA page_size");
    return s;
}
string Stats::json()const{
    return "{\"rows\":"+to_string(rows)+",\"events\":"+to_string(events)+",\"compacted\":"+to_string(compacted)+
        ",\"oldest\":"+nullable(oldest)+",\"newest\":"+nullable(newest)+",\"bytes\":"+to_string(bytes)+
        ",\"freeBytes\":"+to_string(freeBytes)+"}";
}
string Report::json()const{
    return "{\"affected\":"+to_string(affected)+",\"written\":"+to_string(written)+",\"events\":"+to_string(events)+
        ",\"overlaps\":"+to_string(overlaps)+",\"earliest\":"+nullable(earliest)+",\"latest\":"+nullable(latest)+
        ",\"lastId\":"+to_string(lastId)+"}";
}
Report Store::maintain(Maintenance m,bool apply,i64 knownId){
    if(m.before<0||m.before>timestamp()||(!m.erase&&(m.resolution<1||m.resolution>1440)))
        throw std::runtime_error("Bitte einen vergangenen Zeitpunkt und eine gültige Auflösung wählen.");
    Report result;
    const auto through=to_string(m.before);
    const string scope="ts<="+through+" AND until<="+through;
    auto operation=[&]{
        result.lastId=std::max<i64>(0,scalar("SELECT MAX(id) FROM readings WHERE ts<="+through));
        if(apply&&knownId!=result.lastId)throw std::runtime_error("Daten geändert. Bitte Vorschau neu erstellen.");
        result.overlaps=scalar("SELECT COUNT(*) FROM readings WHERE ts<="+through+" AND until>"+through);
        result.events=scalar("SELECT COUNT(*) FROM readings WHERE events<>'' AND "+scope);
        if(m.erase){
            result.affected=scalar("SELECT COUNT(*) FROM readings WHERE "+scope);
            result.earliest=scalar("SELECT MIN(ts) FROM readings WHERE "+scope);
            result.latest=scalar("SELECT MAX(until) FROM readings WHERE "+scope);
            if(apply&&result.affected)exec("DELETE FROM readings WHERE "+scope);
            return;
        }
        // Keep the source cursor immutable until all groups have been validated.
        if(apply)exec("CREATE TEMP TABLE replaced(id INTEGER PRIMARY KEY);"
                      "CREATE TEMP TABLE combined AS SELECT "+columns+" FROM readings WHERE 0;");
        std::unique_ptr<Statement> ids,output;
        if(apply){
            ids=std::make_unique<Statement>(db,"INSERT INTO replaced VALUES(?)");
            output=std::make_unique<Statement>(db,"INSERT INTO combined VALUES("+parameters+")");
        }
        vector<i64> group;
        Row agg;
        const i64 span=m.resolution*minute;
        auto flush=[&]{
            if(group.size()>1){
                if(agg.ts>agg.until||agg.low_pct>agg.high_pct||agg.samples<i64(group.size())||!agg.events.empty())
                    throw std::runtime_error("Fehler beim Prüfen der Zusammenfassung.");
                agg.resolution=m.resolution;
                if(apply){
                    for(auto id:group){ids->reset();ids->bind(1,id);ids->step();}
                    output->write(agg);
                }
                result.affected+=i64(group.size());
                result.written++;
                if(result.earliest<0)result.earliest=agg.ts;
                result.latest=agg.until;
            }
            group.clear();
        };
        rows("WHERE "+scope+" ORDER BY ts,id",[&](const Row& r){
            if(!r.events.empty()||r.origin!="monitor"||r.pct<0||r.resolution>=m.resolution||
               (r.resolution>0&&m.resolution%r.resolution!=0)||r.ts/span!=r.until/span){
                flush();return;
            }
            if(!group.empty()&&(agg.ts/span!=r.ts/span||agg.until>r.ts||r.ts-agg.until>16*minute||
                agg.state!=r.state||agg.ac!=r.ac||(agg.eta_source=="stable_target")!=(r.eta_source=="stable_target")||!agg.sameProfile(r)||agg.target!=r.target||
                agg.target_source!=r.target_source||agg.full_mwh!=r.full_mwh||agg.design_mwh!=r.design_mwh||
                agg.cycles!=r.cycles))flush();
            if(group.empty())agg=r;
            else{
                Row next=r;
                next.ts=agg.ts;next.first_pct=agg.first_pct;
                next.low_pct=std::min(agg.low_pct,r.low_pct);next.high_pct=std::max(agg.high_pct,r.high_pct);
                next.samples+=agg.samples;
                agg=std::move(next);
            }
            group.push_back(r.id);
        });
        flush();
        if(apply){
            output.reset();ids.reset();
            if(scalar("SELECT COUNT(*) FROM replaced")!=result.affected||
               scalar("SELECT COUNT(*) FROM combined")!=result.written||
               scalar("SELECT COALESCE(SUM(samples),0) FROM readings WHERE id IN (SELECT id FROM replaced)")!=
               scalar("SELECT COALESCE(SUM(samples),0) FROM combined"))
                throw std::runtime_error("Die Summen stimmen nicht überein.");
            exec("DELETE FROM readings WHERE id IN (SELECT id FROM replaced);"
                 "INSERT INTO readings("+columns+") SELECT "+columns+" FROM combined;"
                 "DROP TABLE combined; DROP TABLE replaced;");
        }
    };
    if(apply){
        transaction([&]{operation();if(result.affected)set("revision",get("revision")+1);});
    }else{
        exec("BEGIN");
        try{operation();exec("COMMIT");}
        catch(...){sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);throw;}
    }
    return result;
}
void Store::reclaim(){
    exec("PRAGMA incremental_vacuum(4096); PRAGMA wal_checkpoint(PASSIVE);");
}
string Store::snapshot(i64 from,i64 to){
    if(to-from>27*hour||from<0)throw std::runtime_error("Ungültiger Anzeigezeitraum.");
    // One calendar day, including both 23 h and 25 h local days. Do not join across gaps.
    const string where=range(from,to);
    auto series=list("WHERE origin!='windows_usage' AND "+where+" AND ts>="+to_string(std::max<i64>(0,from-day))+" ORDER BY ts,id");
    auto before=list("WHERE origin!='windows_usage' AND ts<"+to_string(from)+" AND until<"+to_string(from)+" ORDER BY ts DESC,id DESC LIMIT 1");
    auto all=latest();
    auto recent=list("WHERE events<>'' ORDER BY ts DESC,id DESC LIMIT 80");
    auto trend=list("WHERE id IN (SELECT MAX(id) FROM readings WHERE full_mwh>0 AND "
                    "(events<>'' OR resolution>0) GROUP BY ts/86400000 ORDER BY ts/86400000 DESC LIMIT 90) ORDER BY ts");
    return "{\"now\":"+to_string(timestamp())+",\"latest\":"+(all?all->json():"null")+
        ",\"runtime\":"+forecasts()+",\"data\":"+jsonRows(series)+",\"prior\":"+(before.empty()?"null":before.front().json())+
        ",\"recent\":"+jsonRows(recent)+",\"trend\":"+jsonRows(trend)+
        ",\"service\":"+(serviceRunning()?"true":"false")+",\"acer\":"+(isAcer()?"true":"false")+
        ",\"cap\":"+to_string(get("cap"))+",\"stats\":"+stats().json()+",\"version\":"+quote(version)+"}";
}
string Store::exportPreview(i64 from,i64 to){
    const string where=range(from,to);
    Statement stmt(db,"SELECT COUNT(*),COUNT(NULLIF(events,'')),SUM(resolution>0),MIN(ts),MAX(until),"
                      "SUM(ts<"+to_string(from)+" OR until>="+to_string(to)+") FROM readings WHERE "+where);
    stmt.step();
    return "{\"rows\":"+to_string(stmt.value())+",\"events\":"+to_string(stmt.value(1))+
        ",\"summaries\":"+to_string(std::max<i64>(0,stmt.value(2)))+
        ",\"first\":"+nullable(stmt.value(3))+",\"last\":"+nullable(stmt.value(4))+
        ",\"crossing\":"+to_string(std::max<i64>(0,stmt.value(5)))+"}";
}
void Store::exportData(i64 from,i64 to,const fs::path& file,const string& extra){
    const string where=range(from,to);
    const fs::path tmp=file.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".partial";
    // Create exclusively. Never follow a pre-existing temporary link.
    HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)throw std::runtime_error("Exportdatei kann nicht angelegt werden.");
    try {
        string buf;
        auto flush=[&]{
            DWORD n=0;
            if(!WriteFile(h,buf.data(),DWORD(buf.size()),&n,nullptr)||n!=buf.size())
                throw std::runtime_error("Speichern fehlgeschlagen. Bitte freien Speicher prüfen.");
            buf.clear();
        };
        buf="{\"type\":\"metadata\",\"schema\":\"win-battery-monitor/1\",\"timezone\":\"UTC\",\"from_inclusive\":"+
            quote(iso(from))+",\"to_exclusive\":"+quote(iso(to))+",\"created\":"+quote(iso(timestamp()))+
            R"(,"units":{"ts":"unix_ms","until":"unix_ms","pct":"%","target":"%","resolution":"min","cpu_min":"%","cpu_max":"%","rate_mw":"mW absolute magnitude, direction from state","_mwh":"mWh","_mv":"mV","_min":"min","_s":"s","_mhz":"MHz","health_pct":"full_mwh / design_mwh x 100"},"missing":"null = not reported or not applicable","events":"pipe separated transitions and observations. gap or start ends continuity. windows_105 only indicates a source transition, never a charge start.","usage_interval":"windows_usage = active DC interval before the monitor began. rate_mw is the interval average. Plan inferred from Windows scheme changes when available. No historical CPU limits, charge target or effective power mode inferred.","eta_note":"settling = source transition, near_target = rounded target reached, stable_target = very low measured charging power and stable energy near cap. Raw charging flag retained.","summary":"Intervals that intersect the requested range are included whole. First, last, min, max and count preserved. Other measurements reflect the last sample. resolution 0 means raw.","target":"user = declared, inferred = recurring plateaus or AC disconnects, conflict = exceeded earlier target. Unknown limits are null.","privacy":"No device IDs, paths, custom plan names or accounts. Optional app usage requires opt-in.","apps_included":)"+
            (extra.empty()?"false":"true")+"}\n";
        rows("WHERE "+where+" ORDER BY ts,id",[&](const Row& r){
            string data=r.json(true);
            if(r.ts<from||r.until>=to){data.pop_back();data+=",\"overlaps_boundary\":true}";}
            buf+=data+'\n';
            if(buf.size()>65536)flush();
        });
        if(!extra.empty())buf+="{\"type\":\"app_usage\",\"data\":"+extra+"}\n";
        flush();
        if(!FlushFileBuffers(h))throw std::runtime_error("Datei konnte nicht vollständig geschrieben werden.");
        CloseHandle(h);h=INVALID_HANDLE_VALUE;
        if(!MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Die Zieldatei ist gesperrt.");
    }catch(...){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);DeleteFileW(tmp.c_str());throw;}
}
}
