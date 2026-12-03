#include "animelogon/scenehost.h"
#include "protocol.h"
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <sddl.h>
#include <userenv.h>
#include <wtsapi32.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cmath>
#include <mutex>
#include "animelogon/bitmap.h"
#include "animelogon/log.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
using Microsoft::WRL::ComPtr;
namespace animelogon::scene {
namespace {
std::atomic<unsigned> serial{0};
std::mutex stationMutex;
std::wstring Access(bool web=false) {
    HANDLE token = nullptr; DWORD n = 0; std::wstring sid;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        GetTokenInformation(token, TokenUser, nullptr, 0, &n);
        std::vector<BYTE> bytes(n);
        if (GetTokenInformation(token, TokenUser, bytes.data(), n, &n)) {
            LPWSTR text = nullptr;
            if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(bytes.data())->User.Sid, &text)) { sid = text; LocalFree(text); }
            if(web&&IsWellKnownSid(reinterpret_cast<TOKEN_USER *>(bytes.data())->User.Sid,WinLocalSystemSid)) {
                DWORD session=0;ProcessIdToSessionId(GetCurrentProcessId(),&session);HANDLE user=nullptr;
                if(session&&WTSQueryUserToken(session,&user)) {
                    GetTokenInformation(user,TokenUser,nullptr,0,&n);bytes.resize(n);
                    if(GetTokenInformation(user,TokenUser,bytes.data(),n,&n)&&ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(bytes.data())->User.Sid,&text)) {
                        sid+=L")(A;;GA;;;"+std::wstring(text);LocalFree(text);
                    }
                    CloseHandle(user);
                }
            }
        }
        CloseHandle(token);
    }
    return L"D:(A;;GA;;;SY)(A;;GA;;;" + sid + (web ? L")(A;;GA;;;LS)" : L")(A;;GA;;;AC)S:(ML;;NW;;;LW)");
}
bool Fail(std::wstring *why, const std::wstring &s) { if (why) *why = s; return false; }
HANDLE ReadOnly(HANDLE source) {
    HANDLE h = nullptr;
    DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &h, FILE_MAP_READ, TRUE, 0);
    return h;
}
std::wstring Path(const std::wstring &dir, const std::wstring &name) {
    std::wstring s = dir + L"\\" + name; std::replace(s.begin(), s.end(), L'/', L'\\'); return s;
}
}
struct Host::State {
    HANDLE commandMap = nullptr, inputMap = nullptr, statusMap = nullptr, process = nullptr, job = nullptr;
    HANDLE outputHandle = nullptr, videoHandle = nullptr;
    HDESK desktop = nullptr; HWINSTA station = nullptr;
    std::wstring profile;
    ipc::Command *command = nullptr;
    ipc::Status *status = nullptr;
    size_t capacity = 0;
    int width = 0, height = 0;
    bool importing = false, received = false;
    bool web = false;
    DWORD childPid = 0;
    LONG frame = 0;
    std::vector<std::array<float,4>> bounds;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> shared, copy, video, readback;
    ComPtr<IDXGIKeyedMutex> mutex, videoMutex;
    ComPtr<ID3D11ShaderResourceView> view;
    ~State() {
        if (command) InterlockedExchange(&command->stop, 1);
        if (process && WaitForSingleObject(process, web ? 3000 : 200) != WAIT_OBJECT_0) TerminateProcess(process, 0);
        if (process) WaitForSingleObject(process, 1000);
        // Wallpaper Engine owns its capture window outside our job. Reclaim this window
        // even when web.exe crashed before its own closeWallpaper cleanup could run.
        if (web && childPid) {
            const auto title=L"Vesper Scene "+std::to_wstring(childPid);
            if(HWND window=FindWindowW(nullptr,title.c_str()))PostMessageW(window,WM_CLOSE,0,0);
        }
        if (job) CloseHandle(job);
        if (process) CloseHandle(process);
        if (command) UnmapViewOfFile(command);
        if (status) UnmapViewOfFile(status);
        for (HANDLE h : {commandMap, inputMap, statusMap, outputHandle, videoHandle}) if (h) CloseHandle(h);
        if (desktop) CloseDesktop(desktop);
        if (station) CloseWindowStation(station);
        if (!profile.empty()) DeleteAppContainerProfile(profile.c_str());
    }
    bool Spawn(const std::vector<HANDLE> &handles, std::wstring *why) {
        std::lock_guard<std::mutex> stationLock(stationMutex);
        std::wstring failure;
        auto record = [&](bool ok, const wchar_t *stage) {
            if (!ok && failure.empty()) failure = Format(L"%s (%lu)", stage, GetLastError());
        };
        HANDLE own = nullptr, token = nullptr;
        PSID package = nullptr, low = nullptr;
        BYTE admin[SECURITY_MAX_SID_SIZE]; DWORD n = sizeof(admin);
        CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, admin, &n);
        SID_AND_ATTRIBUTES deny{admin, 0};
        bool ok = OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &own) != FALSE;
        record(ok, L"opening the parent token");
        if (ok && web) {
            BYTE bytes[SECURITY_MAX_SID_SIZE+sizeof(TOKEN_USER)]{}; DWORD size=0;
            const bool system=GetTokenInformation(own,TokenUser,bytes,sizeof(bytes),&size) &&
                IsWellKnownSid(reinterpret_cast<TOKEN_USER *>(bytes)->User.Sid,WinLocalSystemSid);
            if (system) {
                CloseHandle(own);own=nullptr;
                DWORD session=0;ProcessIdToSessionId(GetCurrentProcessId(),&session);
                // LocalService cannot create Chromium's Local objects in an interactive
                // session. Use that session's user with a restricted token and Chromium sandbox.
                if(session)ok=WTSQueryUserToken(session,&own)!=FALSE;
                else ok=LogonUserW(L"LOCAL SERVICE",L"NT AUTHORITY",nullptr,LOGON32_LOGON_SERVICE,LOGON32_PROVIDER_DEFAULT,&own)!=FALSE;
                record(ok,L"creating the web renderer user token");
            }
        }
        if (ok) ok = CreateRestrictedToken(own, DISABLE_MAX_PRIVILEGE, 1, &deny, 0, nullptr, 0, nullptr, &token) != FALSE;
        record(ok, L"restricting the parent token");
        if (own) CloseHandle(own);
        if (ok && !web) ok = ConvertStringSidToSidW(L"S-1-16-4096", &low) != FALSE;
        if (ok && !web) {
            TOKEN_MANDATORY_LABEL label{{low, SE_GROUP_INTEGRITY}};
            ok = SetTokenInformation(token, TokenIntegrityLevel, &label, sizeof(label) + GetLengthSid(low)) != FALSE;
        }
        if (low) LocalFree(low);
        record(ok, L"creating a restricted low-integrity token");
        DWORD rendererSession=0;ProcessIdToSessionId(GetCurrentProcessId(),&rendererSession);
        const bool windowCapture=web&&rendererSession!=0;
        const std::wstring unique = std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++serial);
        if(!web)profile = L"Vesper.Scene." + unique;
        if (ok && !web) ok = SUCCEEDED(CreateAppContainerProfile(profile.c_str(), L"Vesper Scene", L"Isolated scene renderer", nullptr, 0, &package));
        record(ok, L"creating the AppContainer profile");
        SECURITY_CAPABILITIES caps{}; caps.AppContainerSid = package;
        SIZE_T size = 0;
        const DWORD attributeCount=web ? 1 : 2;
        InitializeProcThreadAttributeList(nullptr, attributeCount, 0, &size);
        std::vector<BYTE> storage(size);
        auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        const bool initialized = InitializeProcThreadAttributeList(list, attributeCount, 0, &size) != FALSE;
        ok = ok && initialized && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            const_cast<HANDLE *>(handles.data()), handles.size() * sizeof(HANDLE), nullptr, nullptr) &&
            (web || UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof(caps), nullptr, nullptr));
        record(ok, L"setting inherited handles and AppContainer attributes");
        job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limit.BasicLimitInformation.ActiveProcessLimit = web ? 24 : 1; limit.ProcessMemoryLimit = 1024ull * 1024 * 1024;
        ok = ok && job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
        record(ok, L"setting the job limits");
        PSECURITY_DESCRIPTOR sd = nullptr;
        ConvertStringSecurityDescriptorToSecurityDescriptorW(Access(web).c_str(), SDDL_REVISION_1, &sd, nullptr);
        SECURITY_ATTRIBUTES sa{sizeof(sa), sd, FALSE};
        std::wstring stationName = L"VesperScene" + unique;
        const std::wstring desktopName = windowCapture?L"Default":L"Renderer"+unique;
        HWINSTA original = GetProcessWindowStation();
        BOOL adminMember = FALSE; CheckTokenMembership(nullptr, admin, &adminMember);
        // Windows permits only administrators to choose a station name. Ordinary users get
        // a noninteractive station named by their authentication ID, plus a private desktop.
        station = windowCapture?OpenWindowStationW(L"WinSta0",FALSE,WINSTA_ALL_ACCESS):CreateWindowStationW(adminMember ? stationName.c_str() : nullptr, 0, WINSTA_ALL_ACCESS, &sa);
        record(station != nullptr, L"creating the private window station");
        if (station) {
            DWORD nameBytes = 0; GetUserObjectInformationW(station, UOI_NAME, nullptr, 0, &nameBytes);
            std::vector<wchar_t> name(nameBytes/sizeof(wchar_t)+1);
            if (GetUserObjectInformationW(station, UOI_NAME, name.data(), nameBytes, &nameBytes)) stationName = name.data();
        }
        if (station && SetProcessWindowStation(station)) {
            desktop = windowCapture?OpenDesktopW(L"Default",0,FALSE,GENERIC_ALL):CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, &sa);
            record(desktop != nullptr, L"creating the private desktop");
            if (!SetProcessWindowStation(original)) ok = false;
        } else {
            record(false, L"selecting the private window station");
        }
        if (sd) LocalFree(sd);
        ok = ok && desktop;
        record(ok, L"creating a private window station and desktop");
        STARTUPINFOEXW si{}; si.StartupInfo.cb = sizeof(si); si.lpAttributeList = list;
        std::wstring desktopPath = stationName + L"\\" + desktopName; si.StartupInfo.lpDesktop = desktopPath.data();
        const std::wstring exe = paths::ModuleDir() + (web ? L"\\web.exe" : L"\\scene.exe");
        std::wstring cmd = L"\"" + exe + L"\"";
        for (HANDLE h : handles) cmd += L" " + std::to_wstring(reinterpret_cast<uintptr_t>(h));
        PROCESS_INFORMATION pi{};
        wchar_t system[MAX_PATH]{}; GetWindowsDirectoryW(system,MAX_PATH);
        std::wstring environment;
        // The LowBox launcher expands the standard profile directories. No application
        // environment, credentials or custom PATH entries are inherited.
        for (const wchar_t *name : {L"ALLUSERSPROFILE",L"APPDATA",L"LOCALAPPDATA",L"PATH",L"ProgramData",
             L"PUBLIC",L"SystemDrive",L"SystemRoot",L"TEMP",L"TMP",L"USERDOMAIN",L"USERNAME",L"USERPROFILE",L"WINDIR"}) {
            wchar_t value[32768]{};
            if (!wcscmp(name,L"PATH")) wcscpy_s(value,(std::wstring(system)+L"\\System32").c_str());
            else if (!GetEnvironmentVariableW(name,value,(DWORD)std::size(value))) continue;
            environment += name; environment += L'='; environment += value; environment += L'\0';
        }
        environment += L'\0';
        LPVOID webEnvironment=nullptr;
        if(web)CreateEnvironmentBlock(&webEnvironment,token,FALSE);
        if (ok) ok = CreateProcessAsUserW(token, exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
            EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
            webEnvironment ? webEnvironment : environment.data(), system, &si.StartupInfo, &pi) != FALSE;
        if(webEnvironment)DestroyEnvironmentBlock(webEnvironment);
        const DWORD error = GetLastError();
        record(ok, L"starting scene.exe");
        if (ok) {
            process = pi.hProcess;
            childPid = pi.dwProcessId;
            ok = AssignProcessToJobObject(job, process) != FALSE;
            if (ok) ok = ResumeThread(pi.hThread) != (DWORD)-1;
            if (!ok) TerminateProcess(process, 0);
            CloseHandle(pi.hThread);
            ALOG(L"scene: %s child %lu, %s desktop, job limit 1 GiB per process", web ? L"web" : L"AppContainer",pi.dwProcessId,windowCapture?L"capture":L"private");
        }
        if (initialized) DeleteProcThreadAttributeList(list);
        if (package) FreeSid(package);
        if (token) CloseHandle(token);
        return ok || Fail(why, failure.empty() ? Format(L"the isolated renderer could not start (%lu)", error) : failure);
    }
};
Host::Host() = default;
Host::~Host() = default;
void Host::Stop() { s_.reset(); }
bool Host::Start(ID3D11Device *device, const Files &files, int width, int height, bool importing, std::wstring *why, const Tier &tier, const Inputs &initial, bool backgroundPreview) {
    Stop();
    if (!device || width <= 0 || height <= 0 || width > 16384 || height > 16384 || (uint64_t)width * height > 64 * 1024 * 1024) return Fail(why, L"invalid scene canvas");
    const auto input = Pack(files);
    if (input.empty()) return Fail(why, L"the scene is too large");
    auto s = std::make_unique<State>(); s->device = device; device->GetImmediateContext(&s->context);
    if(const auto *xml=Find(files,L"scene.xml")) {Document d;std::wstring error;
        s->web=Parse(std::string_view((const char *)xml->bytes.data(),xml->bytes.size()),&d,&error) &&
            (d.base.kind==Kind::Web||d.base.kind==Kind::WallpaperEngine);}
    s->width = width; s->height = height; s->importing = importing;
    ComPtr<IDXGIDevice> dxgi; ComPtr<IDXGIAdapter> adapter; DXGI_ADAPTER_DESC ad{};
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) || FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetDesc(&ad))) return Fail(why, L"cannot identify the scene adapter");
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Access(s->web).c_str(), SDDL_REVISION_1, &sd, nullptr)) return Fail(why, L"cannot protect scene IPC");
    SECURITY_ATTRIBUTES sa{sizeof(sa), sd, TRUE};
    s->capacity = sizeof(ipc::Status) + (importing ? kMaxBundleBytes : 0);
    s->commandMap = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(ipc::Command), nullptr);
    s->inputMap = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, (DWORD)input.size(), nullptr);
    s->statusMap = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, (DWORD)s->capacity, nullptr);
    if (s->commandMap) s->command = static_cast<ipc::Command *>(MapViewOfFile(s->commandMap, FILE_MAP_WRITE, 0, 0, sizeof(ipc::Command)));
    if (s->statusMap) s->status = static_cast<ipc::Status *>(MapViewOfFile(s->statusMap, FILE_MAP_ALL_ACCESS, 0, 0, s->capacity));
    void *p = s->inputMap ? MapViewOfFile(s->inputMap, FILE_MAP_WRITE, 0, 0, input.size()) : nullptr;
    bool ok = s->command && s->status && p;
    if (p) { memcpy(p, input.data(), input.size()); UnmapViewOfFile(p); }
    if (ok) {
        *s->command = ipc::Command{}; *s->status = ipc::Status{};
        s->command->adapter = ad.AdapterLuid; s->command->width = width; s->command->height = height;
        s->command->inputBytes = (uint32_t)input.size(); s->command->outputBytes = (uint32_t)s->capacity;
        s->command->importing = importing;
        s->command->backgroundPreview = backgroundPreview;
        s->command->calibrated = tier.calibrated;
        s->command->startFps = tier.fps == 0 || tier.fps == 30 ? tier.fps : 60;
        s->command->startScale = std::isfinite(tier.scale) ? std::clamp(tier.scale,.5f,1.f) : 1.f;
        s->command->time=initial.time; s->command->day=initial.day; s->command->battery=initial.battery;
        s->command->progress=initial.progress; s->command->playing=initial.playing;
        std::string values;
        for (const auto &[key,value] : initial.values) values+=ToUtf8(key)+"="+ToUtf8(value)+"\n";
        s->command->valuesBytes=(uint32_t)std::min(values.size(),sizeof(s->command->values));
        memcpy(s->command->values,values.data(),s->command->valuesBytes);
    }
    auto texture = [&](ComPtr<ID3D11Texture2D> &t, ComPtr<IDXGIKeyedMutex> &mutex, HANDLE *h, DWORD access) {
        D3D11_TEXTURE2D_DESC d{}; d.Width = width; d.Height = height; d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        ComPtr<IDXGIResource1> resource;
        return SUCCEEDED(device->CreateTexture2D(&d, nullptr, &t)) && SUCCEEDED(t.As(&resource)) &&
            SUCCEEDED(resource->CreateSharedHandle(&sa, access, nullptr, h)) && SUCCEEDED(t.As(&mutex));
    };
    ok = ok && texture(s->shared, s->mutex, &s->outputHandle, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE) &&
               texture(s->video, s->videoMutex, &s->videoHandle, DXGI_SHARED_RESOURCE_READ);
    if (ok) {
        D3D11_TEXTURE2D_DESC d{}; s->shared->GetDesc(&d); d.MiscFlags = 0;
        ok = SUCCEEDED(device->CreateTexture2D(&d, nullptr, &s->copy)) && SUCCEEDED(device->CreateShaderResourceView(s->copy.Get(), nullptr, &s->view));
    }
    LocalFree(sd);
    HANDLE command = ReadOnly(s->commandMap), data = ReadOnly(s->inputMap);
    if (ok && command && data) ok = s->Spawn({command, data, s->statusMap, s->outputHandle, s->videoHandle}, why);
    else { ok = false; Fail(why, L"cannot create scene IPC or textures"); }
    if (command) CloseHandle(command); if (data) CloseHandle(data);
    if (!ok) return false;
    s_ = std::move(s); return true;
}
LONG Host::SetRunning(bool running, const Inputs &in, float refresh, bool redraw) {
    if (!s_) return 0;
    auto &c = *s_->command;
    InterlockedIncrement(&c.sequence);
    c.time = in.time; c.day = in.day; c.battery = in.battery; c.progress = in.progress; c.playing = in.playing;
    c.refresh = std::clamp(refresh, 1.f, s_->web?120.f:60.f);
    std::string text;
    for (const auto &[k, v] : in.values) text += ToUtf8(k) + "=" + ToUtf8(v) + "\n";
    c.valuesBytes = (uint32_t)std::min(text.size(), sizeof(c.values)); memcpy(c.values, text.data(), c.valuesBytes);
    InterlockedIncrement(&c.sequence);
    InterlockedExchange(&c.running, running ? 1 : 0);
    InterlockedExchange(&c.redraw, redraw ? 1 : 0);
    return c.sequence;
}
LONG Host::FrameSequence() const { return s_ ? s_->frame : 0; }
std::vector<std::array<float,4>> Host::Bounds() const { return s_ ? s_->bounds : std::vector<std::array<float,4>>{}; }
bool Host::Poll() {
    if (!s_ || s_->mutex->AcquireSync(1, 0) != S_OK) return false;
    s_->context->CopyResource(s_->copy.Get(), s_->shared.Get()); s_->context->Flush();
    s_->frame = s_->status->sequence;
    s_->bounds.clear();
    for (const auto &raw : s_->status->bounds) {
        std::array<float,4> rect{};
        for (size_t i=0;i<4;++i) rect[i]=std::isfinite(raw[i]) ? std::clamp(raw[i],-2.f,3.f) : 0;
        s_->bounds.push_back(rect);
    }
    s_->mutex->ReleaseSync(0); s_->received = true; return true;
}
bool Host::Ready() const { return s_ && s_->received && s_->status->state == 2; }
bool Host::Failed(std::wstring *why) const {
    if (!s_) { Fail(why, L"renderer is unavailable"); return true; }
    if (WaitForSingleObject(s_->process, 0) == WAIT_OBJECT_0) {
        DWORD code = 0; GetExitCodeProcess(s_->process, &code); Fail(why, Format(L"renderer exited (0x%08X)", code)); return true;
    }
    if (s_->status->state < 0) {
        const std::wstring error(s_->status->error, wcsnlen_s(s_->status->error, std::size(s_->status->error)));
        Fail(why, error.empty() ? L"renderer rejected the scene" : error); return true;
    }
    return false;
}
ID3D11ShaderResourceView *Host::View() const { return s_ && s_->received ? s_->view.Get() : nullptr; }
int Host::width() const { return s_ ? s_->width : 0; }
int Host::height() const { return s_ ? s_->height : 0; }
bool Host::Normalized(Files *files, std::wstring *why) const {
    if (!Ready() || !s_->importing) return Fail(why, L"scene import has not finished");
    const size_t n = s_->status->normalizedBytes;
    if (n > s_->capacity - sizeof(ipc::Status)) return Fail(why, L"renderer returned too many bytes");
    // Copy before parsing: an untrusted child must never race a bounds check on shared data.
    const auto *p = reinterpret_cast<const uint8_t *>(s_->status) + sizeof(ipc::Status);
    const std::vector<uint8_t> snapshot(p, p + n);
    return Unpack(snapshot.data(), snapshot.size(), files, why);
}
std::vector<uint8_t> Host::Bitmap(std::wstring *why) const {
    if (!s_ || !s_->received) { Fail(why, L"no scene frame"); return {}; }
    D3D11_TEXTURE2D_DESC d{}; s_->copy->GetDesc(&d); d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (!s_->readback && FAILED(s_->device->CreateTexture2D(&d, nullptr, &s_->readback))) return {};
    s_->context->CopyResource(s_->readback.Get(), s_->copy.Get());
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(s_->context->Map(s_->readback.Get(), 0, D3D11_MAP_READ, 0, &m))) return {};
    std::vector<uint8_t> bitmap(bitmap::kHeaderBytes + (size_t)s_->width * s_->height * 4);
    if (!bitmap::MakeHeader(s_->width, s_->height, bitmap.data())) { s_->context->Unmap(s_->readback.Get(), 0); return {}; }
    for (int y = 0; y < s_->height; ++y) memcpy(bitmap.data() + bitmap::kHeaderBytes + (size_t)y * s_->width * 4, (uint8_t *)m.pData + (size_t)y * m.RowPitch, (size_t)s_->width * 4);
    s_->context->Unmap(s_->readback.Get(), 0);
    for (size_t at = bitmap::kHeaderBytes + 3; at < bitmap.size(); at += 4) bitmap[at] = 255;
    return bitmap;
}
float Host::Milliseconds() const { return s_ ? s_->status->milliseconds : 0; }
float Host::RenderFps() const { return s_ ? s_->status->renderFps : 0; }
int Host::CaptureFrames() const { return s_ ? s_->status->captureFrames : 0; }
bool Host::Profile(Tier *tier) const {
    if (!Ready()) return false;
    const float fps = s_->status->fps, scale = s_->status->scale;
    if ((fps != 0 && fps != 30 && fps != 60 && !(s_->web&&fps==120)) || !std::isfinite(scale) || scale < .5f || scale > 1) return false;
    *tier = {true,(int)fps,scale}; return true;
}
bool Host::UpdateVideo(const std::function<void(ID3D11Texture2D *)> &draw) {
    if (!s_ || s_->videoMutex->AcquireSync(0, 0) != S_OK) return false;
    draw(s_->video.Get()); s_->context->Flush();
    InterlockedIncrement(&s_->command->videoSequence);
    return s_->videoMutex->ReleaseSync(1) == S_OK;
}
bool Device(ComPtr<ID3D11Device> *out, std::wstring *why) {
    D3D_FEATURE_LEVEL level;
    const HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, out->ReleaseAndGetAddressOf(), &level, nullptr);
    return SUCCEEDED(hr) || Fail(why, Format(L"no hardware scene device (0x%08X)", hr));
}
bool LoadFiles(const std::wstring &dir, bool trusted, Files *files, Document *document, std::wstring *why) {
    Files out;
    auto read = [&](const std::wstring &name, size_t limit) {
        const std::wstring path = Path(dir, name);
        File f{name, {}};
        if (trusted && !secure::IsTrusted(path, why)) return false;
        if (!secure::ReadFileBytes(path, &f.bytes, limit)) return Fail(why, name + L" cannot be read");
        out.push_back(std::move(f)); return true;
    };
    if (!read(L"scene.xml", 64 * 1024) || !Parse(std::string_view((const char *)out.front().bytes.data(), out.front().bytes.size()), document, why)) return false;
    size_t total = out.front().bytes.size();
    for (const auto &name : Assets(*document, true)) {
        if (document->base.kind == Kind::Video && name == document->base.file) continue;
        const size_t dot=name.find_last_of(L'.');const auto ext=dot==std::wstring::npos?L"":name.substr(dot);
        const size_t limit = document->base.kind==Kind::Web||document->base.kind==Kind::WallpaperEngine ? kMaxBundleBytes : ext == L".hlsl" ? kMaxShaderBytes : ext == L".dxbc" ? 1024 * 1024 : ext == L".json" ? kMaxLottieBytes : kMaxBundleBytes;
        if (!read(name, limit) || (total += out.back().bytes.size()) > kMaxBundleBytes) return Fail(why, L"scene assets exceed the size limit");
    }
    *files = std::move(out); return true;
}
}  // namespace animelogon::scene
