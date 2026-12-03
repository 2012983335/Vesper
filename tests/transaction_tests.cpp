#include "check.h"
#include "transaction.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include <filesystem>
#include <fstream>

int UpgradeCrashProbe(const std::wstring &root,const std::string &checkpoint) {
    namespace fs=std::filesystem;
    animelogon::paths::UseSandbox(root);
    engine::FileTransaction transaction(root);
    if(transaction.Begin({L"app.exe",L"new.dll"},L"previous service state")!=ERROR_SUCCESS)return 2;
    const auto pause=[&](const std::string &step) {
        if(checkpoint!=step)return;
        {std::ofstream ready(fs::path(root)/L"checkpoint.txt");ready<<step;}
        Sleep(INFINITE);
    };
    pause("prepared");
    {std::ofstream file(fs::path(root)/L"app.exe");file<<"new-complete-program";}
    pause("replaced");
    {std::ofstream file(fs::path(root)/L"new.dll");file<<"new-library";}
    pause("created");
    if(checkpoint=="restoring")return transaction.Recover({},[&](const std::wstring &) {
        pause("restoring");return DWORD(ERROR_SUCCESS);
    })==ERROR_SUCCESS?0:3;
    if(checkpoint=="committing") {
        {std::ofstream complete(fs::path(root)/L"upgrade-rollback"/L"complete");complete<<"1";}
        pause("committing");
    }
    if(transaction.Commit()!=ERROR_SUCCESS)return 4;
    pause("committed");
    return 0;
}

TEST(UpgradeSurvivesProcessTerminationAtEachFileAndJournalBoundary) {
    namespace fs=std::filesystem;
    wchar_t temp[MAX_PATH]{},program[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);GetModuleFileNameW(nullptr,program,MAX_PATH);
    const auto previous=animelogon::paths::Sandbox();
    for(const auto *checkpoint:{L"prepared",L"replaced",L"created",L"restoring",L"committing",L"committed"}) {
        const auto root=fs::path(temp)/(L"Vesper-upgrade-crash-test-"+animelogon::RandomHex(8));
        fs::create_directories(root);
        {std::ofstream original(root/L"app.exe");original<<"old-complete-program";}
        auto command=L"\""+std::wstring(program)+L"\" --upgrade-crash-probe \""+root.wstring()+L"\" "+checkpoint;
        STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION child{};
        const bool started=CreateProcessW(program,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child)!=FALSE;
        CHECK(started);
        if(started) {
            CloseHandle(child.hThread);
            const auto deadline=GetTickCount64()+10000;
            bool reached=false;
            while(GetTickCount64()<deadline && WaitForSingleObject(child.hProcess,0)==WAIT_TIMEOUT) {
                std::ifstream ready(root/L"checkpoint.txt");std::string step;
                if(ready && std::getline(ready,step) && step==animelogon::ToUtf8(checkpoint)){reached=true;break;}
                Sleep(10);
            }
            CHECK(reached);
            CHECK(TerminateProcess(child.hProcess,123));
            CHECK(WaitForSingleObject(child.hProcess,5000)==WAIT_OBJECT_0);
            CloseHandle(child.hProcess);
            animelogon::paths::UseSandbox(root.wstring());
            engine::FileTransaction recovered(root.wstring());
            CHECK(recovered.Recover({},[](const std::wstring &state) {
                CHECK(state==L"previous service state");return DWORD(ERROR_SUCCESS);
            })==ERROR_SUCCESS);
            CHECK(recovered.Recover()==ERROR_SUCCESS);
            const bool committed=std::wstring(checkpoint)==L"committing" || std::wstring(checkpoint)==L"committed";
            std::ifstream restored(root/L"app.exe");std::string text;std::getline(restored,text);restored.close();
            CHECK(text==(committed?"new-complete-program":"old-complete-program"));
            CHECK(fs::exists(root/L"new.dll")==committed);
            std::printf("upgrade checkpoint %s: %s file set recovered\n",animelogon::ToUtf8(checkpoint).c_str(),committed?"new":"old");
        }
        animelogon::paths::UseSandbox(previous);
        fs::remove_all(root);
    }
}

TEST(InterruptedUpgradeRestoresTheEntireOriginalFileSetBeforeRetry) {
    namespace fs=std::filesystem;
    wchar_t temporary[MAX_PATH]{};GetTempPathW(MAX_PATH,temporary);
    const auto root=fs::path(temporary)/(L"Vesper-upgrade-test-"+animelogon::RandomHex(8));
    const auto previous=animelogon::paths::Sandbox();
    animelogon::paths::UseSandbox(root.wstring());
    fs::create_directories(root);
    {std::ofstream file(root/L"app.exe",std::ios::binary);file<<"old-complete-program";}
    const std::vector<const wchar_t *> files{L"app.exe",L"new.dll"};
    {
        engine::FileTransaction interrupted(root.wstring());
        const auto started=interrupted.Begin(files,L"previous service state");
        if (started!=ERROR_SUCCESS) std::printf("upgrade Begin error=%lu\n",started);
        CHECK(started==ERROR_SUCCESS);
        {std::ofstream file(root/L"app.exe",std::ios::binary);file<<"partial";}
        {std::ofstream file(root/L"new.dll",std::ios::binary);file<<"new";}
        // No destructor rollback: a new process must recover from the durable journal.
    }
    engine::FileTransaction retry(root.wstring());
    CHECK(retry.Begin(files)==ERROR_INVALID_STATE);
    CHECK(retry.Recover([] { return DWORD(ERROR_BUSY); },[](const std::wstring &) { return DWORD(ERROR_SUCCESS); })==ERROR_BUSY);
    CHECK(fs::exists(root/L"new.dll"));
    const auto manifest=root/L"upgrade-rollback"/L"pending.txt";
    const auto length=fs::file_size(manifest);
    {std::ofstream file(manifest,std::ios::binary|std::ios::app);file<<"!bad\n";}
    bool stopped=false;
    CHECK(retry.Recover([&] { stopped=true;return DWORD(ERROR_SUCCESS); },[](const std::wstring &) {return DWORD(ERROR_SUCCESS);})==ERROR_INVALID_DATA);
    CHECK(!stopped);
    CHECK(fs::exists(root/L"new.dll"));
    fs::resize_file(manifest,length);
    HANDLE locked=CreateFileW((root/L"app.exe").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    CHECK(locked!=INVALID_HANDLE_VALUE);
    if (locked!=INVALID_HANDLE_VALUE) {
        CHECK(retry.Recover({},[](const std::wstring &) { return DWORD(ERROR_SUCCESS); })!=ERROR_SUCCESS);
        CHECK(fs::exists(manifest));
        CloseHandle(locked);
    }
    CHECK(retry.Recover({},[](const std::wstring &state) -> DWORD {
        CHECK(state==L"previous service state");
        return ERROR_ACCESS_DENIED;
    })==ERROR_ACCESS_DENIED);
    bool serviceRecovered=false;
    CHECK(retry.Recover({},[&](const std::wstring &state) -> DWORD {
        serviceRecovered=state==L"previous service state";
        return ERROR_SUCCESS;
    })==ERROR_SUCCESS);
    CHECK(serviceRecovered);
    {std::ifstream file(root/L"app.exe",std::ios::binary);std::string text;
     std::getline(file,text);CHECK(text=="old-complete-program");}
    CHECK(!fs::exists(root/L"new.dll"));
    CHECK(retry.Recover()==ERROR_SUCCESS);
    CHECK(retry.Begin(files)==ERROR_SUCCESS);
    {std::ofstream file(root/L"app.exe",std::ios::binary);file<<"new-complete-program";}
    CHECK(retry.Commit()==ERROR_SUCCESS);
    CHECK(retry.Recover()==ERROR_SUCCESS);
    {std::ifstream file(root/L"app.exe",std::ios::binary);std::string text;
     std::getline(file,text);CHECK(text=="new-complete-program");}
    animelogon::paths::UseSandbox(previous);
    fs::remove_all(root);
}
