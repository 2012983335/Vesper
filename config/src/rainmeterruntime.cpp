#include "rainmeterruntime.h"
#include "rainmeterframes.h"
#include "animelogon/log.h"
#include <cstring>
#include <filesystem>

namespace rainmeter {
namespace {
struct WorkerBudget {
    HANDLE job = CreateJobObjectW(nullptr,nullptr);
    WorkerBudget() {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY |
            JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
        limits.BasicLimitInformation.ActiveProcessLimit=64;
        limits.JobMemoryLimit=SIZE_T(2)*1024*1024*1024;
        JOBOBJECT_CPU_RATE_CONTROL_INFORMATION cpu{};
        cpu.ControlFlags=JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP;
        cpu.CpuRate=2500;
        if (job && (!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits)) ||
                    !SetInformationJobObject(job,JobObjectCpuRateControlInformation,&cpu,sizeof(cpu)))) {
            CloseHandle(job);job=nullptr;
        }
    }
    ~WorkerBudget() {if(job)CloseHandle(job);}
};
HANDLE SharedWorkerBudget() {static WorkerBudget budget;return budget.job;}
struct WindowSearch {
    DWORD pid;
    HWND control = nullptr;
    std::vector<HWND> skins;
};
BOOL CALLBACK FindWindows(HWND window, LPARAM parameter) {
    auto &search = *reinterpret_cast<WindowSearch *>(parameter);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != search.pid) return TRUE;
    wchar_t name[128]{};
    GetClassNameW(window, name, 128);
    if (wcscmp(name, L"DummyRainWClass") == 0) search.control = window;
    if (wcscmp(name, L"RainmeterMeterWindow") == 0) search.skins.push_back(window);
    return TRUE;
}
WindowSearch Find(DWORD pid) {
    WindowSearch search{pid};
    EnumWindows(FindWindows, reinterpret_cast<LPARAM>(&search));
    return search;
}
}
Runtime::~Runtime() { Stop(); }
bool Runtime::Running() const {
    return process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
}
DWORD Runtime::ExitCode() const {
    DWORD code=ERROR_INVALID_HANDLE;
    if(process_)GetExitCodeProcess(process_,&code);
    return code;
}
bool Runtime::Responsive() const {
    DWORD_PTR result = 0;
    return Running() && control_ && SendMessageTimeoutW(control_, WM_NULL, 0, 0,
        SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &result) != 0;
}
bool Runtime::HasScriptErrorDialog() const {
    if (!job_) return false;
    struct Search { HANDLE job; bool found; } search{job_, false};
    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        wchar_t title[64]{}, className[32]{};
        if (!IsWindowVisible(window) || !GetClassNameW(window,className,32) || wcscmp(className,L"#32770") ||
            !GetWindowTextW(window,title,64) || wcscmp(title,L"Windows Script Host")) return TRUE;
        auto &search=*reinterpret_cast<Search *>(parameter);
        DWORD pid=0;
        GetWindowThreadProcessId(window,&pid);
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        BOOL belongs=FALSE;
        if (process) {
            IsProcessInJob(process,search.job,&belongs);
            CloseHandle(process);
        }
        search.found=belongs!=FALSE;
        return !search.found;
    },reinterpret_cast<LPARAM>(&search));
    if (search.found) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION counts{};
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        if (QueryInformationJobObject(job_,JobObjectBasicAccountingInformation,&counts,sizeof(counts),nullptr) &&
            QueryInformationJobObject(job_,JobObjectExtendedLimitInformation,&limits,sizeof(limits),nullptr))
            ALOG(L"rainmeter: script dialog in private job; active processes=%lu limit=%lu peak memory=%zu limit=%zu",
                 counts.ActiveProcesses,limits.BasicLimitInformation.ActiveProcessLimit,
                 limits.PeakJobMemoryUsed,limits.JobMemoryLimit);
    }
    return search.found;
}
bool Runtime::Start(const std::wstring &executableInput, const std::wstring &settingsInput, std::wstring *error, const std::function<bool()> &keepGoing) {
    Stop();
    if (error) error->clear();
    std::error_code executableError, settingsError;
    const auto executable=std::filesystem::absolute(executableInput,executableError).lexically_normal().wstring();
    const auto settings=std::filesystem::absolute(settingsInput,settingsError).lexically_normal().wstring();
    if (executableInput.empty() || settingsInput.empty() || executableError || settingsError) {
        if (error) *error=L"Rainmeter executable or settings path cannot be resolved";
        return false;
    }
    const bool haveExecutable = std::filesystem::is_regular_file(executable, executableError);
    const bool haveSettings = std::filesystem::is_regular_file(settings, settingsError);
    if (!haveExecutable || !haveSettings ||
        executable.find(L'"') != std::wstring::npos || settings.find(L'"') != std::wstring::npos) {
        if (error) *error = L"Rainmeter executable or settings file is missing or invalid.";
        return false;
    }
    wchar_t prefix[128]{};
    GetPrivateProfileStringW(L"Rainmeter", L"VesperFramePrefix", L"", prefix, 128, settings.c_str());
    framePrefix_ = prefix;
    if (!frames::ValidPrefix(framePrefix_)) {
        if (error) *error = L"The private Rainmeter frame channel is missing or invalid.";
        return false;
    }
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
        JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_JOB_MEMORY;
    // A refreshing skin may start several short-lived WSH and PowerShell helpers.
    limits.BasicLimitInformation.ActiveProcessLimit = 32;
    limits.JobMemoryLimit = SIZE_T(1024) * 1024 * 1024;
    if (!job_ || !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        if (error) *error = L"Cannot create the Rainmeter process job.";
        Stop(); return false;
    }
    JOBOBJECT_CPU_RATE_CONTROL_INFORMATION cpu{};
    cpu.ControlFlags = JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP;
    // Windows applies a nested job's rate relative to its rate-controlled parent.
    // 40% of the shared 25% budget gives one engine up to 10% of machine CPU.
    cpu.CpuRate = 4000;
    if (!SetInformationJobObject(job_, JobObjectCpuRateControlInformation, &cpu, sizeof(cpu))) {
        if (error) *error = L"Cannot apply the Rainmeter CPU budget.";
        Stop(); return false;
    }
    std::wstring command = L"\"" + executable + L"\" \"" + settings + L"\"";
    const auto directory = std::filesystem::path(executable).parent_path().wstring();
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                        nullptr, directory.c_str(), &startup, &child)) {
        if (error) *error = L"Cannot start Rainmeter (" + std::to_wstring(GetLastError()) + L").";
        Stop(); return false;
    }
    process_ = child.hProcess;
    pid_ = child.dwProcessId;
    ALOG(L"rainmeter: private engine pid=%lu executable=%s settings=%s",pid_,executable.c_str(),settings.c_str());
    const HANDLE sharedBudget=SharedWorkerBudget();
    if (!sharedBudget || !AssignProcessToJobObject(sharedBudget,process_) ||
        !AssignProcessToJobObject(job_, process_) || ResumeThread(child.hThread) == DWORD(-1)) {
        TerminateProcess(process_, 1);
        CloseHandle(child.hThread);
        if (error) *error = L"Cannot supervise the Rainmeter process.";
        Stop(); return false;
    }
    CloseHandle(child.hThread);
    for (int attempt = 0; attempt < 200 && Running() && (!keepGoing || keepGoing()); ++attempt) {
        control_ = Find(pid_).control;
        if (control_) return true;
        Sleep(25);
    }
    if (error) *error = L"Rainmeter did not create its control window within five seconds.";
    Stop(); return false;
}
bool Runtime::Command(const std::wstring &bang) {
    if (!Running() || !control_ || bang.empty() || bang.size() > 32768) return false;
    COPYDATASTRUCT data{1, static_cast<DWORD>((bang.size() + 1) * sizeof(wchar_t)),
                        const_cast<wchar_t *>(bang.c_str())};
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(control_, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data),
                               SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &result) != 0;
}
std::vector<HWND> Runtime::Windows() const { return Running() ? Find(pid_).skins : std::vector<HWND>(); }
HWND Runtime::SkinWindow(const std::wstring &config,const std::wstring &variant) const {
    const auto suffix=L"\\"+config+L"\\"+variant;
    for (const auto window : Windows()) {
        wchar_t caption[32768]{};GetWindowTextW(window,caption,32768);
        const size_t length=wcslen(caption);
        if (length>=suffix.size() && !_wcsicmp(caption+length-suffix.size(),suffix.c_str())) return window;
    }
    return nullptr;
}
bool Runtime::ReadFrame(HWND window, Frame *frame) const {
    if (!frame || !Running() || !window) return false;
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner != pid_) return false;
    const auto name = frames::Name(framePrefix_, window);
    HANDLE mutex = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, (name + L".lock").c_str());
    if (!mutex) return false;
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, (name + L".frame").c_str());
    const void *view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, frames::kMappingBytes) : nullptr;
    bool ready = false;
    const DWORD acquired = view ? WaitForSingleObject(mutex, 0) : WAIT_FAILED;
    if (acquired == WAIT_OBJECT_0 || acquired == WAIT_ABANDONED) {
        const auto &header = *static_cast<const frames::Header *>(view);
        if (header.magic == frames::kMagic && header.version == frames::kVersion && header.sequence &&
            header.window == frames::WindowId(window) && header.width && header.height &&
            header.width <= 8192 && header.height <= 8192 &&
            header.bytes <= frames::kCapacity && uint64_t(header.width) * header.height * 4 == header.bytes &&
            header.opacity <= 255) {
            try {
                Frame next;
                next.width = header.width; next.height = header.height; next.sequence = header.sequence;
                next.x = header.x; next.y = header.y; next.opacity = header.opacity;
                const auto *pixels = reinterpret_cast<const uint8_t *>(&header + 1);
                next.bgra.assign(pixels, pixels + header.bytes);
                *frame = std::move(next);
                ready = true;
            } catch (...) { ready = false; }
        }
        ReleaseMutex(mutex);
    }
    if (view) UnmapViewOfFile(view);
    if (mapping) CloseHandle(mapping);
    CloseHandle(mutex);
    return ready;
}
void Runtime::Stop() {
    if (job_) { TerminateJobObject(job_, 0); CloseHandle(job_); job_ = nullptr; }
    if (process_) { WaitForSingleObject(process_, 2000); CloseHandle(process_); process_ = nullptr; }
    control_ = nullptr;
    pid_ = 0;
    framePrefix_.clear();
}
}

