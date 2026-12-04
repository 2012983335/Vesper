#include "check.h"
#include "bake.h"
#include "parkedplan.h"
#include "animelogon/bitmap.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/settings.h"
#include "animelogon/text.h"
#include "animelogon/wallpaper.h"
#include "animelogon/theme.h"
#include <filesystem>
#include <fstream>
#include <objbase.h>

TEST(BackgroundRefreshFollowsSettingsSnapshotsAndRetriesWithoutAResidentRenderer) {
    parkedplan::Watch watch;
    parkedplan::SettingsStamps settings{};
    CHECK(watch.Due(settings, {}, 5000));
    watch.Planned(true); // Also retry unchanged input after a failed task or a display change.
    CHECK(!watch.Due(settings, {}, 10000));
    settings[1] = {true, 123, 456};
    CHECK(watch.Due(settings, {}, 15000));
    CHECK(!watch.Due(settings, {}, 70000));
    CHECK(watch.Due(settings, {}, 75000));
    settings[2] = {true, 124, 456};
    CHECK(watch.Due(settings, {}, 80000));
}

TEST(BackgroundPreviewFollowsTheSelectedSceneAndSnapshotInIsolation) {
    namespace fs = std::filesystem;
    using namespace animelogon;
    const auto previous = paths::Sandbox();
    const auto root = (fs::temp_directory_path() / (L"Vesper-background-test-" + RandomHex(8))).make_preferred();
    paths::UseSandbox(root.wstring());
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    fs::create_directories(paths::DataDir());
    const auto write = [](const fs::path &path, const std::string &text) {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    };
    const auto read = [](const std::wstring &path) {
        std::vector<uint8_t> bytes;
        CHECK(secure::ReadFileBytes(path, &bytes, 64 * 1024 * 1024));
        return bytes;
    };
    const std::wstring old = L"1111111111111111", current = L"2222222222222222";
    for (const auto &id : {old, current}) {
        const fs::path dir = fs::path(paths::DataDir()) / L"wallpapers" / id;
        WallpaperInfo info;
        info.kind = WallpaperKind::Scene; info.width = info.height = 2; info.name = L"fixture";
        info.sceneTrialWidth = info.sceneTrialHeight = 2;
        info.sceneFps = 60; info.sceneScale = 100; info.sha256 = std::wstring(64, L'0');
        write(dir / L"wallpaper.ini", ToUtf8(SerializeWallpaperInfo(info)));
        write(dir / L"scene.xml", "<scene format=\"1\" name=\"fixture\"><base web=\"web/index.html\"/>"
            "<asset src=\"web/index.html\"/><asset src=\"web/project.json\"/></scene>");
        write(dir / L"web/index.html", "<!doctype html><body>fixture</body>");
        write(dir / L"web/project.json", "{\"type\":\"web\",\"file\":\"index.html\"}");
        std::vector<uint8_t> pixels(16, 255);
        for (size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = id == current ? 255 : 0; pixels[i + 1] = 0; pixels[i + 2] = id == old ? 255 : 0;
        }
        const auto bitmap = bitmap::Build(2, 2, pixels.data(), pixels.size());
        std::ofstream file(dir / L"still.bmp", std::ios::binary);
        file.write(reinterpret_cast<const char *>(bitmap.data()), bitmap.size());
        write(fs::path(paths::DataDir()) / L"themes" / id / L"theme.xml",
            "<theme format=\"1\" name=\"fixture\"><wallpaper ref=\"" + ToUtf8(id) + "\" fit=\"fill\"/></theme>");
    }
    for (const auto &id : {old, current}) {
        WallpaperInfo info; std::wstring why;
        const bool loaded = LoadWallpaper(id, &info, &why);
        if (!loaded) std::fwprintf(stderr, L"background fixture: %s\n", why.c_str());
        CHECK(loaded);
        theme::Theme theme;
        const bool themed = LoadTheme(id, &theme, &why);
        if (!themed) std::fwprintf(stderr, L"background theme fixture: %s\n", why.c_str());
        CHECK(themed);
    }
    const std::string oldSettings = "theme = " + ToUtf8(old) + "\r\n";
    write(paths::SettingsPath(), oldSettings);
    CHECK(LoadSettings(false).theme == old);
    const auto mirrorTime = fs::last_write_time(paths::SettingsPath());
    parkedplan::Watch watch;
    CHECK(watch.Due(parkedplan::SettingsStampOf(paths::SettingsPath()), {}, 5000));
    watch.Planned(true);
    const auto preview = (root / L"preview.png").wstring();
    CHECK(bake::Refresh(preview));
    const auto oldImage = read(preview);
    std::wstring committed;
    CHECK(CommitSettingsSnapshot(FromUtf8(oldSettings), L"theme = " + current + L"\r\n", &committed));
    // Even with a stale compatibility mirror, the new snapshot must trigger and feed the task.
    write(paths::SettingsPath(), oldSettings);
    fs::last_write_time(paths::SettingsPath(), mirrorTime);
    CHECK(watch.Due(parkedplan::SettingsStampOf(paths::SettingsPath()), {}, 10000));
    CHECK(LoadSettings(false).theme == current);
    CHECK(bake::Refresh(preview));
    const auto currentImage = read(preview);
    CHECK(!oldImage.empty() && !currentImage.empty() && oldImage != currentImage);
    CHECK(bake::Refresh(preview));
    CHECK(read(preview) == currentImage);
    CHECK(!fs::exists(paths::BackgroundPath()));
    CHECK(!fs::exists(fs::path(paths::DataDir()) / L"background.key"));
    if (SUCCEEDED(co)) CoUninitialize();
    paths::UseSandbox(previous);
    fs::remove_all(root);
}
