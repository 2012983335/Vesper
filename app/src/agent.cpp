#include "agent.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <cmath>
#include <string>
#include <mutex>
#include <thread>
#include <atomic>
#include <set>

#pragma warning(push)
#pragma warning(disable : 4265 4946 5205)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#pragma warning(pop)

#include "animelogon/instance.h"
#include "animelogon/live.h"
#include "animelogon/raster.h"
#include "animelogon/machine.h"
#include "animelogon/playlist.h"
#include "animelogon/log.h"
#include "animelogon/paths.h"
#include "animelogon/resolve.h"
#include "animelogon/settings.h"
#include "animelogon/text.h"
#include "rainmeterlive.h"

namespace app {
namespace {

using namespace animelogon;
using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession;
using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

constexpr DWORD kTickMs = 100;
constexpr ULONGLONG kThemeMs = 5000;  // how often the theme in use is looked at again
constexpr double kDriftSeconds = 2.0;  // a position further than this from the expected one is sent

uint64_t NowTicks() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    return (uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
}

// Whether any display's theme has a component that shows what is playing.
bool ThemeShowsMedia() {
    const Settings settings = LoadSettings(false);
    if (!settings.media) return false;
    std::vector<std::wstring> monitors{L""};
    if (settings.monitorMode == MonitorMode::PerMonitor)
        for (const auto &[monitor, theme] : settings.screens) monitors.push_back(monitor);
    for (const std::wstring &monitor : monitors) {
        const auto resolved = ResolveTheme(settings,monitor);
        if (resolved.wallpaper && resolved.wallpaper->kind == WallpaperKind::Scene) return true;
        for (const ResolvedComponent &c : resolved.components)
            for (data::Source s : skin::SourcesOf(c.skin))
                if (s == data::Source::Media) return true;
    }
    return false;
}

// The name Windows shows for the app with this AppUserModelID: Start's own.
std::wstring AppName(const std::wstring &aumid) {
    if (aumid.empty()) return {};
    IShellItem *item = nullptr;
    std::wstring name;
    if (SUCCEEDED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, KF_FLAG_DONT_VERIFY, aumid.c_str(), IID_PPV_ARGS(&item)))) {
        wchar_t *display = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &display))) {
            name = display;
            CoTaskMemFree(display);
        }
        item->Release();
    }
    // Apps without a Start entry are known by their program file.
    if (name.empty() || name == aumid) {
        name = aumid;
        if (name.size() > 4 && EqualsNoCase(std::wstring_view(name).substr(name.size() - 4), L".exe")) name.resize(name.size() - 4);
        if (name.find(L'!') != std::wstring::npos || name.find(L'\\') != std::wstring::npos) name.clear();
    }
    return name;
}

uint64_t FileTimeOf(const winrt::Windows::Foundation::DateTime &t) {
    const FILETIME ft = winrt::clock::to_file_time(t);
    return (uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
}

// What is playing now, as the media controls report it.
data::Media Read(const GlobalSystemMediaTransportControlsSessionManager &manager, bool metadata = true) {
    data::Media m;
    const GlobalSystemMediaTransportControlsSession session = manager.GetCurrentSession();
    if (!session) return m;
    const auto playback = session.GetPlaybackInfo();
    switch (playback.PlaybackStatus()) {
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing: m.state = data::MediaState::Playing; break;
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Paused: m.state = data::MediaState::Paused; break;
    default: return m;  // stopped, closed, changing: nothing to show
    }
    if (metadata) {
        const auto properties = session.TryGetMediaPropertiesAsync().get();
        if (properties) {
            m.title = data::CleanText(std::wstring(properties.Title()));
            m.artist = data::CleanText(std::wstring(properties.Artist()));
            m.album = data::CleanText(std::wstring(properties.AlbumTitle()));
        }
        if (m.title.empty()) return data::Media{};
        m.app = data::CleanText(AppName(std::wstring(session.SourceAppUserModelId())));
    }
    if (const auto rate = playback.PlaybackRate()) m.rate = std::max(0.0, rate.Value());
    const auto timeline = session.GetTimelineProperties();
    const double start = std::chrono::duration<double>(timeline.StartTime()).count();
    const double end = std::chrono::duration<double>(timeline.EndTime()).count();
    m.duration = end > start ? end - start : 0.0;
    m.position = std::max(0.0, std::chrono::duration<double>(timeline.Position()).count() - start);
    const uint64_t updated = FileTimeOf(timeline.LastUpdatedTime());
    m.at = updated > 0 && updated <= NowTicks() ? updated : NowTicks();
    return m;
}

// Where `m` says playback is at `now`.
double PositionAt(const data::Media &m, uint64_t now) {
    double p = m.position;
    if (m.state == data::MediaState::Playing && now > m.at) p += (double)(now - m.at) / 1e7 * m.rate;
    return p;
}

// Whether `next` says something the service does not know from `sent`.
bool Differs(const data::Media &sent, const data::Media &next) {
    if (sent.state != next.state || sent.title != next.title || sent.artist != next.artist || sent.album != next.album ||
        sent.app != next.app || sent.duration != next.duration || sent.rate != next.rate)
        return true;
    if (next.state == data::MediaState::None) return false;
    const uint64_t now = NowTicks();
    return std::fabs(PositionAt(sent, now) - PositionAt(next, now)) > kDriftSeconds;
}

class Pipe {
public:
    ~Pipe() { Close(); }
    bool Send(const std::string &message) {
        if (h_ == INVALID_HANDLE_VALUE) {
            h_ = CreateFileW(live::kPipeName, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            if (h_ == INVALID_HANDLE_VALUE) return false;
        }
        OVERLAPPED operation{};
        operation.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!operation.hEvent) return false;
        DWORD wrote=0;
        bool ok=WriteFile(h_,message.data(),(DWORD)message.size(),&wrote,&operation)!=FALSE;
        if (!ok && GetLastError()==ERROR_IO_PENDING) {
            if (WaitForSingleObject(operation.hEvent,1000)!=WAIT_OBJECT_0) CancelIoEx(h_,&operation);
            ok=GetOverlappedResult(h_,&operation,&wrote,TRUE)!=FALSE;
        }
        CloseHandle(operation.hEvent);
        if (ok && wrote==message.size()) return true;
        Close();
        return false;
    }
    void Close() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
    }

private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
};

}  // namespace

struct PreviewMedia::State {
    std::mutex mutex;
    std::atomic<ULONGLONG> wanted{0};
    std::atomic<bool> ready{false};
    data::Media media;
    HANDLE stop = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread worker;
    State() {
        worker=std::thread([this] {
            const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
            while (WaitForSingleObject(stop,500) == WAIT_TIMEOUT) {
                data::Media next;
                const bool active=wanted.load() > GetTickCount64();
                try {
                    if (active) {
                        if (!manager) manager=GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                        next=Read(manager,false);
                    } else manager=nullptr;
                } catch (...) { manager=nullptr; }
                std::lock_guard<std::mutex> lock(mutex); media=std::move(next); ready=active;
            }
            manager=nullptr; if (SUCCEEDED(com)) CoUninitialize();
        });
    }
    ~State() { SetEvent(stop); worker.join(); CloseHandle(stop); }
};
PreviewMedia::PreviewMedia() = default;
PreviewMedia::~PreviewMedia() = default;
data::Media PreviewMedia::Get(bool enabled, bool *ready) {
    if (!enabled) { if (s_) s_->wanted=0; if (ready) *ready=true; return {}; }
    if (!s_) s_=std::make_unique<State>();
    const auto now=GetTickCount64();
    if (s_->wanted.exchange(now+1500) <= now) s_->ready=false;
    if (ready) *ready=s_->ready.load();
    std::lock_guard<std::mutex> lock(s_->mutex); return s_->media;
}

int RunAgent() {
    instance::Guard only;
    if (only.Acquire(L"Local\\Vesper.Agent") == instance::Result::AlreadyRunning) return 0;
    HANDLE stop=CreateEventW(nullptr,TRUE,FALSE,live::AgentStopName(GetCurrentProcessId()).c_str());
    if (!stop) return 1;
    if (paths::CreateDirectories(paths::UserDataDir())) log::Open(paths::UserDataDir() + L"\\agent.log");
    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    Pipe pipe;
    live::Live sent;
    bool connected = false, showing = false;
    ULONGLONG themeAt = 0, mediaAt=0;
    RainmeterLive skins;
    std::vector<RainmeterEntry> entries;
    size_t sentSlots=0;
    ALOG(L"agent: started");
    while (WaitForSingleObject(stop,0)==WAIT_TIMEOUT) {
        const ULONGLONG tick = GetTickCount64();
        if (!themeAt || tick - themeAt >= kThemeMs) {
            themeAt = tick;
            const bool shows = ThemeShowsMedia();
            if (shows != showing) ALOG(L"agent: the theme in use %s what is playing", shows ? L"shows" : L"does not show");
            showing = shows;
            Settings settings=LoadSettings(false);
            const auto selected=playlist::LastSelection(settings);
            if (!selected.empty() && !settings.activePlaylist.empty()) settings.theme=selected;
            std::set<std::wstring> themes{ResolveTheme(settings,L"").themeId};
            if (settings.monitorMode==MonitorMode::PerMonitor)
                for (const auto &[monitor,theme] : settings.screens) themes.insert(ResolveTheme(settings,monitor).themeId);
            entries.clear();
            if (settings.components && !machine::IsElevated()) for (const auto &theme : themes)
                for (const auto &entry : RainmeterEntries(theme))
                    if (entry.visible && entries.size()<raster::kSlots) entries.push_back(entry);
            skins.SetEntries(entries);
        }
        live::Live next=sent;
        if (!mediaAt || tick-mediaAt>=1000) {
            mediaAt=tick;
            next.media={};
            if (showing) {
            try {
                if (!manager) manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                next.media = Read(manager);
            } catch (const winrt::hresult_error &e) {
                ALOG(L"agent: the media controls could not be read (0x%08X)", (unsigned)e.code());
                manager = nullptr;
            }
            }
        }
        if (!connected || tick-mediaAt<kTickMs || Differs(sent.media, next.media)) {
            const bool ok = pipe.Send(live::Serialize(next, false));
            if (ok != connected) ALOG(L"agent: %s the service", ok ? L"connected to" : L"cannot reach");
            connected = ok;
            if (ok) sent = next;
        }
        const size_t slots=std::max(sentSlots,entries.size());
        if (connected) for (size_t slot=0;slot<slots;++slot) {
            raster::Frame frame;
            frame.header.slot=(uint32_t)slot;
            if (slot<entries.size()) {
                rainmeter::Frame pixels;
                std::wstring error;
                if (skins.Read(entries[slot].id,&pixels,&error)) {
                    frame.header.width=pixels.width; frame.header.height=pixels.height;
                    frame.header.sequence=pixels.sequence; frame.header.opacity=pixels.opacity;
                    frame.header.x=entries[slot].x; frame.header.y=entries[slot].y; frame.header.size=entries[slot].size;
                    const auto &entry=entries[slot];
                    if (entry.canvasWidth>0 && entry.canvasHeight>0) {
                        frame.header.x=100*(entry.layoutX+pixels.width/2.0)/entry.canvasWidth;
                        frame.header.y=100*(entry.layoutY+pixels.height/2.0)/entry.canvasHeight;
                        frame.header.size=100*pixels.height/entry.canvasHeight;
                    }
                    wcscpy_s(frame.header.theme,entries[slot].theme.c_str());
                    frame.pixels=std::move(pixels.bgra);
                }
            }
            if (!pipe.Send(raster::Packet(frame))) { connected=false;break; }
        }
        sentSlots=connected?entries.size():0;
        WaitForSingleObject(stop,kTickMs);
    }
    CloseHandle(stop);
    return 0;
}

}  // namespace app
