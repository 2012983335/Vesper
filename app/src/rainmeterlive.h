#pragma once
#include "rainmeterlibrary.h"
#include "rainmeterruntime.h"
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
namespace app {
class RainmeterLive {
public:
    RainmeterLive();
    ~RainmeterLive();
    void SetEntries(const std::vector<RainmeterEntry> &entries);
    bool Read(const std::wstring &id, rainmeter::Frame *frame, std::wstring *error, std::wstring *diagnostic=nullptr);
private:
    bool Wanted(const std::wstring &id);
    void Run();
    std::wstring engine_, workRoot_;
    std::atomic<bool> stop_{false};
    std::mutex mutex_;
    std::vector<RainmeterEntry> wanted_;
    struct Result { rainmeter::Frame frame; std::wstring error, diagnostic; };
    std::map<std::wstring,Result> results_;
    std::thread thread_;
};
}
