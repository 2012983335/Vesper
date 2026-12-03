#include "check.h"
#include "animelogon/settings.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include <filesystem>
#include <fstream>

TEST(SettingsSnapshotsSurviveInterruptedWritesAndMergeIndependentWriters) {
    using namespace animelogon;
    namespace fs=std::filesystem;
    wchar_t temporary[MAX_PATH]{};GetTempPathW(MAX_PATH,temporary);
    const auto root=fs::path(temporary)/(L"Vesper-settings-test-"+RandomHex(8));
    const auto previous=paths::Sandbox();
    paths::UseSandbox(root.wstring());
    fs::create_directories(paths::DataDir());
    Settings initial;
    const auto baseline=SerializeSettings(initial);
    {std::ofstream file(paths::SettingsPath(),std::ios::binary);file<<ToUtf8(baseline);}
    auto first=initial;first.media=false;
    std::wstring committed;
    CHECK(CommitSettingsSnapshot(baseline,SerializeSettings(first),&committed));
    auto second=initial;second.tray=false;
    CHECK(CommitSettingsSnapshot(baseline,SerializeSettings(second),&committed));
    const auto merged=LoadSettings(false);
    CHECK(!merged.media && !merged.tray);
    {
        std::fstream file(paths::SettingsPath()+L".snapshot0",std::ios::binary|std::ios::in|std::ios::out);
        std::string originalHeader(20,'\0');file.read(originalHeader.data(),20);
        file.seekp(0);file<<"00000000000000000003";file.close();
        CHECK(!LoadSettings(false).tray);
        file.open(paths::SettingsPath()+L".snapshot0",std::ios::binary|std::ios::in|std::ios::out);
        file.seekp(0);file<<originalHeader;
    }
    // Simulate a power loss while overwriting the newer slot and the compatibility mirror.
    {std::ofstream file(paths::SettingsPath()+L".snapshot1",std::ios::binary);file<<"incomplete";}
    {std::ofstream file(paths::SettingsPath(),std::ios::binary);file<<"theme = brok";}
    const auto recovered=LoadSettings(false);
    CHECK(!recovered.media && recovered.tray);
    CHECK(CommitSettingsSnapshot(SerializeSettings(recovered),SerializeSettings(second),&committed));
    CHECK(!LoadSettings(false).tray);
    // Start two independent writers with the same old baseline and wait for both.
    fs::remove(paths::SettingsPath()+L".snapshot0");
    fs::remove(paths::SettingsPath()+L".snapshot1");
    {std::ofstream file(paths::SettingsPath(),std::ios::binary);file<<ToUtf8(baseline);}
    wchar_t program[MAX_PATH]{};
    GetModuleFileNameW(nullptr,program,MAX_PATH);
    std::vector<HANDLE> writers;
    for (const auto field:{L"media",L"tray"}) {
        auto command=L"\""+std::wstring(program)+L"\" --settings-writer \""+root.wstring()+L"\" "+field;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION child{};
        const bool started=CreateProcessW(program,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child)!=FALSE;
        CHECK(started);
        if (started) {writers.push_back(child.hProcess);CloseHandle(child.hThread);}
    }
    for (HANDLE writer:writers) {
        CHECK(WaitForSingleObject(writer,10000)==WAIT_OBJECT_0);
        DWORD result=1;
        CHECK(GetExitCodeProcess(writer,&result) && result==0);
        CloseHandle(writer);
    }
    const auto simultaneous=LoadSettings(false);
    CHECK(!simultaneous.media && !simultaneous.tray);
    {std::ofstream lock(paths::SettingsPath()+L".lock",std::ios::binary);}
    fs::remove(paths::SettingsPath());
    auto missingMirror=simultaneous;missingMirror.media=true;
    CHECK(CommitSettingsSnapshot(SerializeSettings(simultaneous),SerializeSettings(missingMirror),&committed));
    const auto afterMissingMirror=LoadSettings(false);
    CHECK(afterMissingMirror.media && !afterMissingMirror.tray);
    paths::UseSandbox(previous);
    // root is a generated test subtree under the OS temporary directory.
    fs::remove_all(root);
}
