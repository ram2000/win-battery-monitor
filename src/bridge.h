#pragma once
#include "monitor.h"
#include <condition_variable>
#include <deque>
#include <mutex>

namespace wbm {
constexpr UINT resultsReady=WM_APP+47;
struct Request {
    i64 id=0;
    string command;
    vector<i64> args;
    fs::path file;
    i64 arg(size_t n)const{
        if(n>=args.size())throw std::runtime_error("Unvollständige Anfrage.");
        return args[n];
    }
};
class Bridge {
    HWND owner=nullptr;
    std::mutex guard;
    std::condition_variable cv;
    std::deque<Request> queue;
    std::deque<string> replies;
    std::thread worker;
    std::atomic<bool> closing{false},cancel{false};
    string lastUsage;
    i64 usageFrom=0,usageTo=0;
    std::optional<Maintenance> pending;
    Report preview;
    void background();
    string execute(const Request& req);
    void respond(i64 id,const string& data,const string& error={});
 public:
    void start(HWND window);
    void receive(const string& message);
    std::deque<string> take();
    void stop();
};
}
