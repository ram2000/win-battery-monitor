#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <knownfolders.h>
// Some Windows SDK releases guard this typedef but expose its uses unconditionally.
typedef const char *sqlite3_filename;
#include <winsqlite/winsqlite3.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace wbm {
namespace fs = std::filesystem;
using std::string;
using std::wstring;
using std::to_string;
using std::vector;
using i64 = std::int64_t;
inline constexpr wchar_t serviceName[] = L"WinBatteryMonitor";
inline constexpr wchar_t displayName[] = L"Win Battery Monitor";
inline constexpr char version[] = "1.1.0";
inline constexpr i64 minute=60000, hour=60*minute, day=24*hour;
inline i64 timestamp() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
struct Handle {
    HANDLE h=nullptr;
    explicit Handle(HANDLE value=nullptr) : h(value) {}
    ~Handle(){ if (valid()) CloseHandle(h); }
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    bool valid() const { return h && h!=INVALID_HANDLE_VALUE; }
};
string utf8(const wstring&);
wstring wide(const string&);
string quote(const string&);
string iso(i64);
string number(double,int decimals=1);
i64 asInt(const string&);
vector<string> split(const string&,char);
fs::path known(const KNOWNFOLDERID&);
fs::path exePath();
fs::path dataDir();
void localData(const fs::path&);
void launch(const wstring&);
void console(const string&);
string resource(int id);
string readSetting(const wchar_t* key,const wchar_t* name);
bool isAcer();
bool serviceRunning();

// Times are UTC milliseconds. A missing measurement is stored as SQL NULL.
// The row at the end of a rollup carries its final observed settings.
#define WBM_INTS(F) \
 F(ts) F(until) F(resolution) F(samples) F(pct) F(first_pct) F(low_pct) F(high_pct) \
 F(remaining_mwh) F(full_mwh) F(design_mwh) F(cycles) F(voltage_mv) F(rate_mw) \
 F(ac) F(charging) F(discharging) F(saver) F(effective_mode) \
 F(cpu_min) F(cpu_max) F(cpu_max_1) F(boost) F(epp) F(freq_mhz) F(screen_s) F(sleep_s) \
 F(cpu_max_ac) F(cpu_max_dc) F(target) F(eta_min)
#define WBM_TEXT(F) F(state) F(plan) F(plan_id) F(target_source) F(events) F(origin) F(eta_source)
struct Row {
    i64 id=0;
#define FIELD(name) i64 name=-1;
    WBM_INTS(FIELD)
#undef FIELD
#define FIELD(name) string name;
    WBM_TEXT(FIELD)
#undef FIELD
    explicit Row(i64 when=0) { ts=until=when; resolution=0; samples=1; origin="monitor"; }
    void point() { low_pct=high_pct=first_pct=pct; until=ts; }
    void mark(const string& flag) {
        if(flag.empty()) return;
        if(!events.empty()) events+='|';
        events+=flag;
    }
    bool has(const string& flag) const { return ("|"+events+"|").find("|"+flag+"|")!=string::npos; }
    bool sameProfile(const Row&) const;
    string json(bool forExport=false) const;
};
Row measure(int effectiveMode=-1);
vector<Row> windowsHistory(i64 since);
struct PlanChange {i64 ts; string oldId, newId;};
vector<PlanChange> planChanges();
vector<Row> readWindowsSessions(const string& raw,const vector<PlanChange>& changes,i64 since,i64 before);
vector<Row> historicalUsage(i64 since,i64 before);
string forecastJson(const vector<Row>& measurements,const Row& latest);
struct Stats {
    i64 rows=0, events=0, compacted=0, oldest=-1, newest=-1, bytes=0, freeBytes=0;
    string json() const;
};
struct Maintenance {
    i64 before, resolution;
    bool erase;
};
struct Report {
    i64 affected=0, written=0, events=0, overlaps=0, earliest=-1, latest=-1, lastId=0;
    string json() const;
};
struct Store {
    fs::path path;
    sqlite3* db=nullptr;
    explicit Store(const fs::path&,bool initialize=false);
    ~Store();
    Store(const Store&)=delete;
    Store& operator=(const Store&)=delete;
    void exec(const string&);
    i64 scalar(const string&);
    void transaction(const std::function<void()>&);
    void rows(const string& clause,const std::function<void(const Row&)>&);
    vector<Row> list(const string& clause);
    std::optional<Row> latest();
    void insert(const Row&);
    void set(const string&,i64);
    i64 get(const string&,i64 fallback=0);
    Stats stats();
    Report maintain(Maintenance,bool apply,i64 knownId=-1);
    void importOnce(vector<Row>);
    void importUsage();
    string forecasts();
    void reclaim();
    string snapshot(i64 from,i64 to);
    void exportData(i64 from,i64 to,const fs::path&,const string& extra="");
    string exportPreview(i64 from,i64 to);
};
struct Collector {
    Store& store;
    bool acer;
    i64 capSetting=0;
    int historical=0;
    i64 revision=0,plateauSince=0,lastEvidence=0;
    i64 settleUntil=0,lowSince=0,lowEnergy=0;
    void evidence();
    std::optional<Row> previous;
    explicit Collector(Store&,bool);
    bool record(Row,string cause="",bool force=false);
    void target(Row&,const std::optional<Row>&);
    void estimate(Row&);
};
int startService();
int runTray();
int openWindow(bool selftest=false);
int runChecks(const fs::path&);
int initData(i64 cap,bool history);
int sessionCollector();
void signalCollector(DWORD event);
void requestSample();
inline constexpr DWORD endSession=0xfffe;
inline bool sessionOnly=false;
inline void useSession(){
    sessionOnly=true;
    localData(known(FOLDERID_LocalAppData)/L"WinBatteryMonitor"/L"data");
}
string cpuCheck(unsigned seconds,const std::function<bool()>& cancelled);
string systemUsage(i64 from,i64 to);
string parseEnergy(const wstring&,const wstring&,i64,i64);
int energyHelper(const wstring& channel,i64 from,i64 to);
}
