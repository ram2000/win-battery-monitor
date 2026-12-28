#include "bridge.h"
#include <commdlg.h>

namespace wbm {
namespace {
fs::path chooseFile(HWND owner){
    wchar_t file[32768]{};
    auto base=wstring(L"Win-Battery-Monitor-")+wide(iso(timestamp()).substr(0,10))+L".jsonl";
    wcscpy_s(file,base.c_str());
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=owner;
    dialog.lpstrTitle=L"Diagnoseprotokoll lokal speichern";
    dialog.lpstrFilter=L"JSON Lines (*.jsonl)\0*.jsonl\0\0";
    dialog.lpstrDefExt=L"jsonl";
    dialog.lpstrFile=file;dialog.nMaxFile=32768;
    dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOREADONLYRETURN;
    if(!GetSaveFileNameW(&dialog)){
        if(CommDlgExtendedError())throw std::runtime_error("Speicherdialog konnte nicht geöffnet werden.");
        return {};
    }
    fs::path path(file);
    if(_wcsicmp(path.extension().c_str(),L".jsonl")!=0||path.filename().wstring().find(L':')!=wstring::npos)
        throw std::runtime_error("Bitte eine .jsonl-Datei auswählen.");
    return path;
}
}
void Bridge::start(HWND window){
    owner=window;worker=std::thread([this]{background();});
}
void Bridge::stop(){
    closing=true;cancel=true;cv.notify_all();
    if(worker.joinable())worker.join();
}
void Bridge::respond(i64 id,const string& data,const string& error){
    string msg="{\"id\":"+to_string(id)+(error.empty()?",\"data\":"+data:",\"error\":"+quote(error))+"}";
    {
        std::lock_guard lock(guard);
        replies.emplace_back(std::move(msg));
    }
    PostMessageW(owner,resultsReady,0,0);
}
std::deque<string> Bridge::take(){
    std::lock_guard lock(guard);
    std::deque<string> batch;batch.swap(replies);return batch;
}
void Bridge::receive(const string& message){
    if(closing||message.size()>180)return;
    Request req;
    try{
        auto parts=split(message,'|');
        if(parts.size()<2||parts.size()>7)return;
        req.id=asInt(parts[0]);
        if(req.id<1||req.id>1000000000)return;
        req.command=parts[1];
        for(size_t i=2;i<parts.size();i++){
            i64 v=asInt(parts[i]);if(v<0||v>32503680000000LL)throw std::runtime_error("Wert außerhalb des Bereichs.");
            req.args.push_back(v);
        }
        if(req.command=="cancel"){
            cancel=true;respond(req.id,"true");return;
        }
        if(req.command=="windows"){
            auto result=ShellExecuteW(owner,L"open",L"ms-settings:batterysaver-usagedetails",nullptr,nullptr,SW_SHOW);
            if(INT_PTR(result)<=32)throw std::runtime_error("Windows-Einstellungen konnten nicht geöffnet werden.");
            respond(req.id,"true");return;
        }
        if(req.command=="export"){
            req.file=chooseFile(owner);
            if(req.file.empty()){respond(req.id,"null");return;}
        }
        if(req.command=="apply"){
            const auto wording=req.arg(1)==0?
                L"Alle in der Vorschau genannten Einträge einschließlich der Ereignisse endgültig löschen?":
                L"Einzelwerte im gewählten Zeitraum unwiderruflich durch die Vorschau-Zusammenfassungen ersetzen?";
            if(MessageBoxW(owner,wording,displayName,MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES){
                respond(req.id,"null");return;
            }
        }
        if(req.command=="cpu")cancel=false;
        {
            std::lock_guard lock(guard);
            if(queue.size()>=12)throw std::runtime_error("Bitte die laufende Auswertung abwarten.");
            queue.emplace_back(std::move(req));
        }
        cv.notify_one();
    }catch(const std::exception& e){if(req.id>0)respond(req.id,"null",e.what());}
}
void Bridge::background(){
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    while(true){
        Request req;
        {
            std::unique_lock lock(guard);
            cv.wait(lock,[&]{return closing.load()||!queue.empty();});
            if(closing)break;
            req=std::move(queue.front());queue.pop_front();
        }
        try{respond(req.id,execute(req));}
        catch(const std::exception& e){respond(req.id,"null",e.what());}
    }
    if(SUCCEEDED(co))CoUninitialize();
}
string Bridge::execute(const Request& req){
    auto arg=[&](size_t n){return req.arg(n);};
    auto& op=req.command;
    if(op=="cpu"||op=="energy"){
        lastUsage.clear();
        if(op=="cpu"){
            if(arg(0)>60)throw std::runtime_error("Maximal 60 Sekunden.");
            usageFrom=timestamp();lastUsage=cpuCheck(unsigned(arg(0)),[this]{return closing.load()||cancel.load();});
            usageTo=timestamp();
        }else{
            usageFrom=arg(0);usageTo=arg(1);lastUsage=systemUsage(usageFrom,usageTo);
        }
        return lastUsage;
    }
    if(op=="forget"){lastUsage.clear();usageFrom=usageTo=0;return "true";}
    if(op=="refresh"){requestSample();return "true";}
    Store db(dataDir()/L"history.sqlite");
    if(op=="snapshot"){
        auto snapshot=db.snapshot(arg(0),arg(1));
        const Collector evidence(db,isAcer());
        snapshot.pop_back();
        Handle event(OpenEventW(EVENT_MODIFY_STATE,FALSE,L"Local\\WinBatteryMonitor.Refresh.v1"));
        snapshot+=",\"evidence\":"+to_string(evidence.historical)+",\"session\":"+string(sessionOnly?"true":"false")+
               ",\"session_running\":"+(sessionOnly&&event.valid()?"true":"false")+"}";
        return snapshot;
    }
    if(op=="cap"){
        auto limit=arg(0);
        if(limit!=0&&(limit<50||limit>100))throw std::runtime_error("Ungültiges Ladeziel.");
        db.set("cap",limit);requestSample();return "true";
    }
    if(op=="exportPreview")return db.exportPreview(arg(0),arg(1));
    if(op=="export"){
        if(arg(2)&&(lastUsage.empty()||usageFrom<arg(0)||usageTo>arg(1)))
            throw std::runtime_error("Bitte den Exportzeitraum so wählen, dass er die Programmanalyse vollständig enthält.");
        db.exportData(arg(0),arg(1),req.file,arg(2)?lastUsage:"");
        return "{\"saved\":true,\"bytes\":"+to_string(fs::file_size(req.file))+"}";
    }
    if(op=="preview"){
        pending.reset();
        Maintenance next{arg(0),arg(1),arg(1)==0};
        preview=db.maintain(next,false);
        if(preview.affected>0)pending=next;
        return preview.json();
    }
    if(op=="apply"){
        if(!pending||pending->before!=arg(0)||pending->resolution!=arg(1)||preview.lastId!=arg(2))
            throw std::runtime_error("Bitte zuerst die passende Vorschau laden.");
        auto chosen=*pending;pending.reset();
        auto result=db.maintain(chosen,true,preview.lastId);
        requestSample();
        return result.json();
    }
    if(op=="reclaim"){
        auto before=db.stats();
        db.reclaim();
        auto after=db.stats();
        return "{\"before\":"+before.json()+",\"after\":"+after.json()+"}";
    }
    throw std::runtime_error("Unbekannte Aktion.");
}
}
