#include "rainmeterlive.h"
#include "rainmetersession.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
#include "animelogon/log.h"
#include <algorithm>
#include <memory>
#include <filesystem>
#include <fstream>
#include <cstring>
namespace app {
namespace {
std::wstring EngineLogTail(const std::wstring &directory) {
    std::ifstream input(std::filesystem::path(directory)/L"Rainmeter.log",std::ios::binary);
    if (!input) return {};
    char encoding[2]{};input.read(encoding,2);
    const bool unicode=(unsigned char)encoding[0]==0xff && (unsigned char)encoding[1]==0xfe;
    input.clear();input.seekg(0,std::ios::end);const auto length=input.tellg();
    if (length<=2) return {};
    std::streamoff start=length>65536?std::streamoff(length)-65536:unicode?2:0;
    if (unicode && start%2) --start;
    input.seekg(start);
    std::string bytes(size_t(std::streamoff(length)-start),'\0');input.read(bytes.data(),bytes.size());
    std::wstring text;
    if (unicode) {text.resize(bytes.size()/2);memcpy(text.data(),bytes.data(),text.size()*2);}
    else text=animelogon::FromUtf8(bytes);
    // Drop a partial first line; its missing prefix may have identified sensitive data.
    if (start>2) {
        const auto newline=text.find(L'\n');
        if (newline==text.npos) return {};
        text.erase(0,newline+1);
    }
    return text;
}
std::wstring EngineDiagnostic(const std::wstring &directory) {
    const auto text=EngineLogTail(directory);
    const auto errorAt=text.rfind(L"ERRO ("), warningAt=text.rfind(L"WARN (");
    const auto at=errorAt==text.npos?warningAt:warningAt==text.npos?errorAt:std::max(errorAt,warningAt);
    if (at==text.npos) return {};
    return animelogon::log::Redact(text.substr(at,std::min<size_t>(512,text.find_first_of(L"\r\n",at)-at)));
}
void CleanStoppedWorkers(const std::wstring &root) {
    namespace fs=std::filesystem;
    std::error_code error;
    for (fs::directory_iterator it(root,error),end;!error && it!=end;it.increment(error)) {
        const auto name=it->path().filename().wstring();
        const auto last=name.find(L'-',17);
        if (name.size()<28 || name[16]!=L'-' || last==std::wstring::npos ||
            name.substr(0,16).find_first_not_of(L"0123456789abcdef")!=std::wstring::npos ||
            name.substr(last+1).find_first_not_of(L"0123456789abcdef")!=std::wstring::npos) continue;
        const auto number=name.substr(17,last-17);
        if (number.empty() || number.size()>10 || number.find_first_not_of(L"0123456789")!=std::wstring::npos) continue;
        const auto parsed=wcstoull(number.c_str(),nullptr,10);
        if (!parsed || parsed>MAXDWORD) continue;
        HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,(DWORD)parsed);
        const bool stopped=process?WaitForSingleObject(process,0)==WAIT_OBJECT_0:GetLastError()==ERROR_INVALID_PARAMETER;
        if (process) CloseHandle(process);
        if (stopped) animelogon::secure::RemoveTree(it->path().wstring());
    }
}
struct Worker {
    rainmeter::Runtime runtime;
    std::wstring directory, diagnostic, config, variant;
    HWND window = nullptr;
    ULONGLONG began=GetTickCount64();
    ULONGLONG retryAt=0;
    ULONGLONG diagnosticAt=0;
    unsigned retries=0;
    unsigned missedHeartbeats=0;
    ULONGLONG heartbeatAt=0;
    bool started=false;
    std::map<std::wstring,std::wstring> variables;
    ~Worker() {
        runtime.Stop();
        if (!directory.empty() && !diagnostic.empty()) {
            const auto tail=EngineLogTail(directory);
            if (!tail.empty()) {
                const auto bytes=animelogon::ToUtf8(animelogon::log::Redact(tail));
                const auto error=animelogon::secure::WriteBytes(diagnostic,bytes.data(),bytes.size(),L"D:P(A;;FA;;;OW)(A;;FA;;;SY)");
                if (error!=ERROR_SUCCESS) ALOG(L"rainmeter: cannot preserve engine diagnostics (%lu)",error);
            }
        }
        if (!directory.empty()) animelogon::secure::RemoveTree(directory);
    }
};
}
RainmeterLive::RainmeterLive() :
    engine_(animelogon::paths::ModuleDir()+L"runtime\\rainmeter"),
    workRoot_(animelogon::paths::UserDataDir()+L"\\rainmeter-working"),
    thread_([this]{
        try { Run(); }
        catch (const std::exception &failure) {
            ALOG(L"rainmeter: rendering manager stopped after exception: %hs",failure.what());
            std::lock_guard<std::mutex> lock(mutex_);
            const std::string message=failure.what();
            for (const auto &entry : wanted_) {
                auto &result=results_[entry.id];result.frame={};result.error.assign(message.begin(),message.end());
            }
        }
    }) {}
RainmeterLive::~RainmeterLive() {
    stop_=true;
    if (thread_.joinable()) thread_.join();
}
void RainmeterLive::SetEntries(const std::vector<RainmeterEntry> &entries) {
    std::lock_guard<std::mutex> lock(mutex_);
    wanted_=entries;
    if (wanted_.size()>16) {
        for (size_t index=16;index<wanted_.size();++index) {
            auto &result=results_[wanted_[index].id];
            result.frame={};result.error=L"The original-skin renderer supports at most 16 simultaneous components.";
        }
        wanted_.resize(16);
    }
}
bool RainmeterLive::Wanted(const std::wstring &id) {
    if (stop_) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    return std::any_of(wanted_.begin(),wanted_.end(),[&](const auto &entry){return entry.id==id;});
}
bool RainmeterLive::Read(const std::wstring &id, rainmeter::Frame *frame, std::wstring *error,std::wstring *diagnostic) {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if (!lock.owns_lock()) return false;
    const auto found=results_.find(id);
    if (found==results_.end()) return false;
    if (error) *error=found->second.error;
    if (diagnostic) *diagnostic=found->second.diagnostic;
    if (found->second.frame.bgra.empty()) return false;
    if (frame) *frame=found->second.frame;
    return true;
}
void RainmeterLive::Run() {
    CleanStoppedWorkers(workRoot_);
    std::map<std::wstring,std::unique_ptr<Worker>> workers;
    while (!stop_) {
        std::vector<RainmeterEntry> entries;
        { std::lock_guard<std::mutex> lock(mutex_); entries=wanted_; }
        for (auto it=workers.begin();it!=workers.end();) {
            if (!std::any_of(entries.begin(),entries.end(),[&](const auto &entry){return entry.id==it->first && entry.variables==it->second->variables;})) {
                { std::lock_guard<std::mutex> lock(mutex_);results_.erase(it->first); }
                it=workers.erase(it);
            } else ++it;
        }
        for (const auto &entry : entries) {
            if (stop_) break;
            auto found=workers.find(entry.id);
            unsigned retries=0;
            if (found!=workers.end() && found->second->started && !found->second->runtime.Running()) {
                auto &failed=*found->second;
                if (!failed.retryAt) {
                    failed.retryAt=GetTickCount64()+1000;
                    ALOG(L"rainmeter: component %s engine exited (code=0x%08lX); completed recovery attempts=%u (limit=2)",entry.id.c_str(),failed.runtime.ExitCode(),failed.retries);
                }
                if (failed.retries<2 && GetTickCount64()>=failed.retryAt) {
                    retries=failed.retries+1;
                    workers.erase(found);
                    found=workers.end();
                }
            }
            if (found==workers.end()) {
                auto worker=std::make_unique<Worker>();
                worker->retries=retries;worker->variables=entry.variables;
                worker->directory=workRoot_+L"\\"+entry.id+L"-"+std::to_wstring(GetCurrentProcessId())+L"-"+animelogon::RandomHex(8);
                worker->diagnostic=workRoot_+L"\\"+entry.id+L"-"+std::to_wstring(retries)+L".log";
                rainmeter::PreparedSkin prepared;
                std::wstring error;
                const auto keepGoing=[this,id=entry.id]{return Wanted(id);};
                bool ready=rainmeter::PrepareSkin(engine_,entry.file,entry.root,worker->directory,&prepared,&error,keepGoing);
                if (ready && !ApplyRainmeterProperties(entry,worker->directory)) {
                    ready=false;error=L"Cannot apply saved skin settings to the rendering session";
                }
                if (ready && worker->runtime.Start(prepared.engine,prepared.settings,&error,keepGoing)) {
                    worker->started=true;
                    worker->config=prepared.config;worker->variant=prepared.variant;
                    if (!worker->runtime.Command(L"[!ActivateConfig \""+prepared.config+L"\" \""+prepared.variant+L"\"]"))
                        error=L"Cannot activate the Rainmeter skin";
                }
                { std::lock_guard<std::mutex> lock(mutex_);results_[entry.id].error=error; }
                found=workers.emplace(entry.id,std::move(worker)).first;
            }
            auto &worker=*found->second;
            if (worker.started && worker.runtime.Running() && GetTickCount64()-worker.heartbeatAt>=1000) {
                worker.heartbeatAt=GetTickCount64();
                worker.missedHeartbeats=worker.runtime.Responsive()?0:worker.missedHeartbeats+1;
                if (worker.missedHeartbeats>=3) {
                    ALOG(L"rainmeter: component %s is unresponsive; stopping its private job",entry.id.c_str());
                    worker.runtime.Stop();
                    std::lock_guard<std::mutex> lock(mutex_);
                    results_[entry.id].frame={};
                    results_[entry.id].error=L"Rainmeter stopped responding; restarting the private engine.";
                    continue;
                }
            }
            if (GetTickCount64()-worker.diagnosticAt>1000) {
                worker.diagnosticAt=GetTickCount64();
                const auto diagnostic=EngineDiagnostic(worker.directory);
                std::lock_guard<std::mutex> lock(mutex_);results_[entry.id].diagnostic=diagnostic;
            }
            if (!worker.runtime.Running()) {
                std::lock_guard<std::mutex> lock(mutex_);
                auto &result=results_[entry.id];
                if (worker.started && worker.retries>=2)
                    result.error=L"Rainmeter repeatedly exited; automatic recovery stopped after two retries. Disable this skin and inspect its plugins.";
                else if (result.error.empty()) result.error=L"Rainmeter process exited before rendering the skin";
                result.frame={};
                continue;
            }
            if (!IsWindow(worker.window)) {
                worker.window=worker.runtime.SkinWindow(worker.config,worker.variant);
            }
            if (!worker.window) {
                if (GetTickCount64()-worker.began>10000) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    results_[entry.id].error=L"The skin did not create a display window";
                }
                continue;
            }
            rainmeter::Frame frame;
            if (worker.runtime.ReadFrame(worker.window,&frame)) {
                std::lock_guard<std::mutex> lock(mutex_);
                results_[entry.id].frame=std::move(frame);
                results_[entry.id].error.clear();
            } else if (GetTickCount64()-worker.began>10000) {
                std::lock_guard<std::mutex> lock(mutex_);
                if (results_[entry.id].frame.bgra.empty()) results_[entry.id].error=L"The skin did not provide a valid frame";
            }
        }
        Sleep(33);
    }
}
}
