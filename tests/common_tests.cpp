#include "check.h"

#include <windows.h>

#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include "maintenance.h"

#include "animelogon/i18n.h"
#include "animelogon/log.h"
#include "rainmeter.h"
#include "animelogon/background.h"
#include "animelogon/others.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/settings.h"
#include "animelogon/text.h"
#include "animelogon/wallpaper.h"

using namespace animelogon;
int UpgradeCrashProbe(const std::wstring &root,const std::string &checkpoint);

TEST(DiagnosticsRedactVirtualCredentialsAndRequestUrls) {
    const auto text=log::Redact(L"failed https://weather.invalid/path?apiKey=VIRTUAL_SECRET\nAPIKey = VIRTUAL_KEY\nAuthorization: Bearer VIRTUAL_TOKEN\nnormal status=401");
    CHECK(text.find(L"VIRTUAL_SECRET")==text.npos);
    CHECK(text.find(L"VIRTUAL_KEY")==text.npos);
    CHECK(text.find(L"VIRTUAL_TOKEN")==text.npos);
    CHECK(text.find(L"status=401")!=text.npos);
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);
    const auto root=std::filesystem::path(temp)/(L"Vesper-export-test-"+RandomHex(8));
    const auto old=paths::Sandbox();
    paths::UseSandbox(root.wstring());
    std::filesystem::create_directories(paths::UserDataDir());
    const auto logfile=std::filesystem::path(paths::UserDataDir())/L"app.log";
    {std::ofstream stream(logfile);stream<<"status=401\n{\"apiKey\":\"VIRTUAL_SECRET\"}";}
    auto exported=app::maintenance::Diagnostics(Settings{});
    CHECK(exported.find(L"status=401")!=exported.npos && exported.find(L"VIRTUAL_SECRET")==exported.npos);
    {std::ofstream stream(logfile);stream<<"Authorization: "<<std::string(140000,'x')<<"VIRTUAL_TRAILING_SECRET";}
    CHECK(app::maintenance::Diagnostics(Settings{}).find(L"VIRTUAL_TRAILING_SECRET")==std::wstring::npos);
    paths::UseSandbox(old);
    std::filesystem::remove_all(root);
}

TEST(ParseIntRejectsGarbage) {
    long long v = 0;
    CHECK(ParseInt(L" 42 ", &v) && v == 42);
    CHECK(ParseInt(L"-7", &v) && v == -7);
    CHECK(!ParseInt(L"4x", &v));
    CHECK(!ParseInt(L"", &v));
    CHECK(!ParseInt(L"99999999999999999999", &v));
}

// The settings app asks without administrator rights, whatever is installed here.
TEST(OtherLogonProgramsAreFoundWithoutRights) {
    const std::vector<others::Program> found = others::Installed();
    for (const others::Program &p : found) CHECK(!p.name.empty() && p.name.size() <= 80);
    bool anyOn = false;
    for (const others::Program &p : found) anyOn = anyOn || p.on;
    CHECK(others::AnyOn() == anyOn);
}

TEST(HashKeyIsStable) {
    CHECK(HashKey(L"") == L"cbf29ce484222325");
    CHECK(HashKey(L"\\\\?\\DISPLAY#ABC#1") == HashKey(L"\\\\?\\DISPLAY#ABC#1"));
    CHECK(HashKey(L"a") != HashKey(L"b"));
}

TEST(SettingsRoundTrip) {
    Settings s;
    s.monitorMode = MonitorMode::PerMonitor;
    s.theme = L"0123456789abcdef";
    s.screens[L"00000000000000aa"] = L"fedcba9876543210";
    s.audio.enabled = true;
    s.audio.device = L"{0.0.0.00000000}.{guid}";
    s.audio.volume = 55;
    s.audio.videoTrack.enabled = false;
    s.audio.videoTrack.volume = 30;
    s.audio.videoYields = false;
    std::vector<std::wstring> problems;
    const Settings t = ParseSettings(SerializeSettings(s), &problems);
    CHECK(problems.empty());
    CHECK(t.monitorMode == MonitorMode::PerMonitor);
    CHECK(t.theme == s.theme);
    CHECK(t.screens.size() == 1 && t.screens.at(L"00000000000000aa") == L"fedcba9876543210");
    CHECK(t.audio.enabled && t.audio.device == s.audio.device && t.audio.volume == 55);
    CHECK(!t.audio.videoTrack.enabled && t.audio.videoTrack.volume == 30);
    CHECK(!t.audio.videoYields);
}

TEST(SettingsDefaultsAreConservative) {
    const Settings s = ParseSettings(L"");
    CHECK(!s.audio.enabled);
    // The video's sound gives way to other sound unless told otherwise.
    CHECK(s.audio.videoYields);
    CHECK(!s.desktopAutoExit);
    CHECK(s.monitorMode == MonitorMode::Duplicate);
    CHECK(s.theme == L"default" && s.screens.empty());
}

TEST(DesktopAutoExitSettingsRoundTripAndValidation) {
    std::vector<std::wstring> problems;
    const Settings s = ParseSettings(L"theme = default\ndesktop_auto_exit = true\n", &problems);
    CHECK(problems.empty() && s.desktopAutoExit && s.media && s.tray);
    CHECK(ParseSettings(SerializeSettings(s)).desktopAutoExit);
    CHECK(!ParseSettings(L"theme = default\ndesktop_auto_exit = false\n").desktopAutoExit);
    CHECK(!ParseSettings(L"theme = default\ndesktop_auto_exit = maybe\n", &problems).desktopAutoExit);
    CHECK(problems.size() == 1);
}

TEST(SettingsRejectBadValues) {
    std::vector<std::wstring> problems;
    const Settings s =
        ParseSettings(L"theme = default\naudio = maybe\nvideo = ../../x\naudio_volume = 400\nscreen.zz = 1\nfoo = 1\n", &problems);
    CHECK(problems.size() == 5);
    CHECK(!s.audio.enabled);
    CHECK(s.audio.volume == 80);
    CHECK(s.screens.empty());
}

// The sign-in background must be byte-identical across versions; see background.h.
TEST(BackgroundBytesNeverChange) {
    const std::vector<uint8_t> a = background::Render();
    const std::vector<uint8_t> b = background::Render();
    CHECK(a == b);
    std::wstring bytes(a.begin(), a.end());
    const std::wstring hash = HashKey(bytes);
    if (hash != L"217c6c415a1511ef") std::printf("  background hash %ls, %zu bytes\n", hash.c_str(), a.size());
    CHECK(hash == L"217c6c415a1511ef");
}

TEST(PlainAbsolutePaths) {
    CHECK(paths::IsPlainAbsolute(L"C:\\"));
    CHECK(paths::IsPlainAbsolute(L"C:\\Users\\a\\AppData\\Local\\Vesper\\import\\0123456789ab"));
    CHECK(!paths::IsPlainAbsolute(L""));
    CHECK(!paths::IsPlainAbsolute(L"relative\\path"));
    CHECK(!paths::IsPlainAbsolute(L"C:relative"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\..\\b"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\.\\b"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\\\b"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a/b"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\b:stream"));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\b."));
    CHECK(!paths::IsPlainAbsolute(L"C:\\a\\b "));
    CHECK(!paths::IsPlainAbsolute(L"\\\\?\\C:\\a"));
    CHECK(!paths::IsPlainAbsolute(L"\\\\server\\share\\a"));
}

TEST(PathsWithin) {
    const std::wstring root = L"C:\\ProgramData\\Vesper";
    CHECK(paths::IsWithin(root, root));
    CHECK(paths::IsWithin(L"C:\\ProgramData\\Vesper\\videos\\x", root));
    CHECK(paths::IsWithin(L"c:\\programdata\\vesper\\LOGS", root));
    CHECK(!paths::IsWithin(L"C:\\ProgramData\\VesperX", root));
    CHECK(!paths::IsWithin(L"C:\\ProgramData", root));
    CHECK(!paths::IsWithin(L"C:\\ProgramData\\Vesper\\..\\Other", root));
    CHECK(paths::IsWithin(L"C:\\Program Files\\Vesper", L"C:\\Program Files"));
    CHECK(paths::IsWithin(L"D:\\x", L"D:\\"));
    CHECK(!paths::IsWithin(L"D:\\x", L"C:\\"));
}

namespace {

std::vector<uint8_t> Wav(uint32_t dataBytes) {
    std::vector<uint8_t> w(kWavHeaderBytes + dataBytes, 0);
    auto put32 = [&](size_t at, uint32_t v) { std::memcpy(w.data() + at, &v, 4); };
    auto put16 = [&](size_t at, uint16_t v) { std::memcpy(w.data() + at, &v, 2); };
    std::memcpy(w.data(), "RIFF", 4);
    put32(4, 36 + dataBytes);
    std::memcpy(w.data() + 8, "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);
    put16(22, 2);
    put32(24, 48000);
    put32(28, 192000);
    put16(32, 4);
    put16(34, 16);
    std::memcpy(w.data() + 36, "data", 4);
    put32(40, dataBytes);
    return w;
}

}  // namespace

TEST(CanonicalWav) {
    const std::vector<uint8_t> good = Wav(400);
    CHECK(IsCanonicalWav(good.data(), good.size(), good.size()));
    CHECK(!IsCanonicalWav(good.data(), good.size(), good.size() + 4));  // trailing bytes
    CHECK(!IsCanonicalWav(good.data(), 43, good.size()));
    const std::vector<uint8_t> empty = Wav(0);
    CHECK(!IsCanonicalWav(empty.data(), empty.size(), empty.size()));
    const std::vector<uint8_t> odd = Wav(402);
    CHECK(!IsCanonicalWav(odd.data(), odd.size(), odd.size()));
    std::vector<uint8_t> mono = Wav(400);
    mono[22] = 1;
    CHECK(!IsCanonicalWav(mono.data(), mono.size(), mono.size()));
    std::vector<uint8_t> rate = Wav(400);
    rate[24] = 0x44;  // 44100 would be 0xAC44
    CHECK(!IsCanonicalWav(rate.data(), rate.size(), rate.size()));
    std::vector<uint8_t> riff = Wav(400);
    riff[4] ^= 1;
    CHECK(!IsCanonicalWav(riff.data(), riff.size(), riff.size()));
}

TEST(Mp4Head) {
    const uint8_t mp4[12] = {0, 0, 0, 0x18, 'f', 't', 'y', 'p', 'm', 'p', '4', '2'};
    CHECK(LooksLikeMp4(mp4, sizeof(mp4)));
    CHECK(!LooksLikeMp4(mp4, 8));
    const uint8_t other[12] = {0, 0, 0, 0x18, 'm', 'o', 'o', 'v', 0, 0, 0, 0};
    CHECK(!LooksLikeMp4(other, sizeof(other)));
}

namespace {

// A fresh directory under %TEMP%, in its long form so final paths compare equal.
std::wstring ScratchDir() {
    wchar_t temp[MAX_PATH + 1], longer[32768];
    GetTempPathW(ARRAYSIZE(temp), temp);
    const DWORD n = GetLongPathNameW(temp, longer, ARRAYSIZE(longer));
    std::wstring dir = n && n < ARRAYSIZE(longer) ? longer : temp;
    while (!dir.empty() && dir.back() == L'\\') dir.pop_back();
    dir += L"\\animelogon-test-" + RandomHex(6);
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool WriteSmall(const std::wstring &path, const char *text) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    const bool ok = WriteFile(h, text, (DWORD)std::strlen(text), &wrote, nullptr) != FALSE;
    CloseHandle(h);
    return ok;
}

}  // namespace

TEST(OpenPlainFileRefusesLinks) {
    const std::wstring dir = ScratchDir();
    const std::wstring file = dir + L"\\a.txt";
    CHECK(WriteSmall(file, "hello"));
    std::wstring why;
    HANDLE h = secure::OpenPlainFile(file, &why);
    CHECK(h != INVALID_HANDLE_VALUE);
    std::vector<uint8_t> bytes;
    CHECK(h != INVALID_HANDLE_VALUE && secure::ReadHandleBytes(h, &bytes, 64) && bytes.size() == 5);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);

    // A second name for the same file.
    const std::wstring link = dir + L"\\b.txt";
    CHECK(CreateHardLinkW(link.c_str(), file.c_str(), nullptr));
    h = secure::OpenPlainFile(file, &why);
    CHECK(h == INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);

    h = secure::OpenPlainFile(dir + L"\\sub\\..\\a.txt", &why);
    CHECK(h == INVALID_HANDLE_VALUE);
    h = secure::OpenPlainFile(dir, &why);
    CHECK(h == INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);

    CHECK(secure::RemoveTree(dir) == ERROR_SUCCESS);
    CHECK(GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES);
}

TEST(RemoveTreeRemovesNested) {
    const std::wstring dir = ScratchDir();
    CHECK(CreateDirectoryW((dir + L"\\a").c_str(), nullptr));
    CHECK(CreateDirectoryW((dir + L"\\a\\b").c_str(), nullptr));
    CHECK(WriteSmall(dir + L"\\a\\b\\c.txt", "x"));
    CHECK(WriteSmall(dir + L"\\d.txt", "y"));
    SetFileAttributesW((dir + L"\\d.txt").c_str(), FILE_ATTRIBUTE_READONLY);
    CHECK(secure::RemoveTree(dir) == ERROR_SUCCESS);
    CHECK(GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(secure::RemoveTree(dir) == ERROR_SUCCESS);  // already gone
}

TEST(LanguagesComeFromWindowsLocaleNames) {
    using i18n::Lang;
    Lang l = Lang::En;
    CHECK(i18n::FromLocaleName(L"zh-CN", &l) && l == Lang::ZhHans);
    CHECK(i18n::FromLocaleName(L"zh-SG", &l) && l == Lang::ZhHans);
    CHECK(i18n::FromLocaleName(L"zh-TW", &l) && l == Lang::ZhHant);
    CHECK(i18n::FromLocaleName(L"zh-HK", &l) && l == Lang::ZhHant);
    CHECK(i18n::FromLocaleName(L"zh-Hant-MO", &l) && l == Lang::ZhHant);
    CHECK(i18n::FromLocaleName(L"zh-Hans-HK", &l) && l == Lang::ZhHans);
    CHECK(i18n::FromLocaleName(L"ja-JP", &l) && l == Lang::Ja);
    CHECK(i18n::FromLocaleName(L"en-GB", &l) && l == Lang::En);
    CHECK(!i18n::FromLocaleName(L"ko-KR", &l));
    CHECK(!i18n::FromLocaleName(L"jam", &l));  // a language whose code merely starts the same
    CHECK(i18n::FromTag(L"zh-hant", &l) && l == Lang::ZhHant && !i18n::FromTag(L"zh", &l));
}

TEST(StringsFallBackToSimplifiedChineseAndFillTheirPlaces) {
    i18n::UseText(i18n::Lang::En, R"({"a": "One {n} of {total}", "esc": "q\"é\n"})",
                  u8R"({"a": "第 {n} 个", "only.zh": "仅中文", "label.面板 {n}": "面板 {n}", "label.颜色": "颜色"})");
    CHECK(i18n::Tr("a", {{L"n", L"2"}, {L"total", L"5"}}) == L"One 2 of 5");
    CHECK(i18n::Tr("esc") == L"q\"é\n");
    CHECK(i18n::Tr("only.zh") == L"仅中文");
    CHECK(i18n::Tr("not.there") == L"not.there" && !i18n::Has("not.there"));
    // A label the files carry, numbered or not; one they lack as written.
    CHECK(i18n::Label(L"面板 3") == L"面板 3" && i18n::Label(L"颜色") == L"颜色");
    CHECK(i18n::Label(L"Mine") == L"Mine");
    i18n::UseText(i18n::Lang::En, R"({"label.面板 {n}": "Panel {n}"})", "{}");
    CHECK(i18n::Label(L"面板 12") == L"Panel 12");
    CHECK(!i18n::ParseTable("[]", [](void *, std::string_view, const std::wstring &) {}, nullptr));
    CHECK(!i18n::ParseTable(R"({"a": 1})", [](void *, std::string_view, const std::wstring &) {}, nullptr));
    i18n::Use(i18n::Lang::ZhHans);
}

int main(int argc, char **argv) {
    if(argc==4 && !std::strcmp(argv[1],"--upgrade-crash-probe"))
        return UpgradeCrashProbe(FromUtf8(argv[2]),argv[3]);
    if (argc==4 && !std::strcmp(argv[1],"--settings-writer")) {
        paths::UseSandbox(FromUtf8(argv[2]));
        Settings initial, desired;
        if (!std::strcmp(argv[3],"media")) desired.media=false;
        else if (!std::strcmp(argv[3],"tray")) desired.tray=false;
        else return 2;
        std::wstring committed;
        return CommitSettingsSnapshot(SerializeSettings(initial),SerializeSettings(desired),&committed)?0:1;
    }
    if((argc==4||argc==5) && !std::strcmp(argv[1],"--rainmeter-probe")){
        const auto scratch=FromUtf8(argv[3]);paths::CreateDirectories(scratch);
        const auto began=GetTickCount64();
        const auto result=rainmeter::Read(FromUtf8(argv[2]),scratch,[&]{return argc==4||GetTickCount64()-began<(ULONGLONG)std::strtoul(argv[4],nullptr,10);});
        size_t index=0;
        for(const auto &component:result.components){
            for(const auto &path:{scratch+L"\\converted.xml",scratch+L"\\converted-"+std::to_wstring(index)+L".xml"}){
                HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(file!=INVALID_HANDLE_VALUE){DWORD written=0;WriteFile(file,component.xml.data(),(DWORD)component.xml.size(),&written,nullptr);CloseHandle(file);}
            }
            ++index;
            std::printf("converted: %s [%s] omitted=%s\n",ToUtf8(component.name).c_str(),ToUtf8(component.source).c_str(),ToUtf8(component.note).c_str());
        }
        if(result.components.empty())std::printf("rejected: %s\n",ToUtf8(result.error.empty()?(result.rejected.empty()?L"no clock":result.rejected.front()):result.error).c_str());
        return result.components.empty()?3:0;
    }
    if(argc==3 && !std::strcmp(argv[1],"--crash-probe")){log::Open(FromUtf8(argv[2]));log::InstallCrashHandler();RaiseException(0xE0000099,EXCEPTION_NONCONTINUABLE,0,nullptr);return 2;}
    // --dump-background <file>: writes the PNG, for looking at it.
    if (argc == 3 && !std::strcmp(argv[1], "--dump-background")) {
        const std::vector<uint8_t> png = background::Render();
        FILE *f = std::fopen(argv[2], "wb");
        if (!f) return 1;
        std::fwrite(png.data(), 1, png.size(), f);
        std::fclose(f);
        return 0;
    }
    // The strings in the language the expectations are written in, whatever this machine shows.
    i18n::Use(i18n::Lang::ZhHans);
    return check::RunAll();
}

TEST(SettingsKeepTheTrayAndTheRecentThemes) {
    const Settings d = ParseSettings(L"theme = default\r\n");
    CHECK(d.tray && d.trayRecent == kTrayRecent && d.recent.empty());
    Settings s;
    s.tray = false;
    s.trayRecent = 8;
    s.recent = {L"0123456789abcdef", L"default"};
    std::vector<std::wstring> problems;
    const Settings t = ParseSettings(SerializeSettings(s), &problems);
    CHECK(problems.empty());
    CHECK(!t.tray && t.trayRecent == 8 && t.recent == s.recent);
    // What is not a theme's id is left out, the rest kept in order once; a count out of range
    // keeps the default.
    problems.clear();
    const Settings u = ParseSettings(
        L"theme = default\r\ntray_recent = 11\r\nrecent = 0123456789abcdef, ../x,default,0123456789abcdef\r\n", &problems);
    CHECK(problems.size() == 2);
    CHECK(u.trayRecent == kTrayRecent);
    CHECK(u.recent == (std::vector<std::wstring>{L"0123456789abcdef", L"default"}));
    std::wstring many = L"theme = default\r\nrecent = ";
    for (int i = 1; i <= 12; ++i) {
        wchar_t id[17];
        swprintf_s(id, L"%016x", i);
        many += (i > 1 ? L"," : L"") + std::wstring(id);
    }
    const Settings v = ParseSettings(many);
    CHECK(v.recent.size() == kRecentMax && v.recent.front() == L"0000000000000001");
    CHECK(ParseSettings(L"theme = default\r\nrecent = \r\n").recent.empty());
}
