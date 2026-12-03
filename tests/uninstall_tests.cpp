#include "check.h"
#include "winapi_hook.h"
#include "engine.h"
#include "animelogon/machine.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include <filesystem>
#include <fstream>
#include <shlobj.h>

namespace {
bool denyStop=false,denyPolicy=true,serviceDeleted=false;
std::wstring shortcuts;
using SetValue=LSTATUS (WINAPI *)(HKEY,LPCWSTR,DWORD,DWORD,const BYTE *,DWORD);
SetValue originalSet=nullptr;
BOOL WINAPI NoWindows(WNDENUMPROC,LPARAM){return TRUE;}
SC_HANDLE WINAPI OpenManager(LPCWSTR,LPCWSTR,DWORD) {
    if(denyStop){SetLastError(ERROR_ACCESS_DENIED);return nullptr;}
    return reinterpret_cast<SC_HANDLE>(1);
}
SC_HANDLE WINAPI FakeOpenService(SC_HANDLE,LPCWSTR,DWORD){return reinterpret_cast<SC_HANDLE>(2);}
BOOL WINAPI CloseService(SC_HANDLE){return TRUE;}
BOOL WINAPI StopService(SC_HANDLE,DWORD,SERVICE_STATUS *){SetLastError(ERROR_SERVICE_NOT_ACTIVE);return FALSE;}
BOOL WINAPI FakeDeleteService(SC_HANDLE){serviceDeleted=true;return TRUE;}
HRESULT WINAPI FakeKnownFolder(REFKNOWNFOLDERID,DWORD,HANDLE,PWSTR *path) {
    const size_t bytes=(shortcuts.size()+1)*sizeof(wchar_t);
    *path=static_cast<PWSTR>(CoTaskMemAlloc(bytes));
    if(!*path)return E_OUTOFMEMORY;
    memcpy(*path,shortcuts.c_str(),bytes);
    return S_OK;
}
void WINAPI NoShellNotification(LONG,UINT,LPCVOID,LPCVOID){}
LSTATUS WINAPI DenyPolicyWrite(HKEY key,LPCWSTR name,DWORD reserved,DWORD type,const BYTE *bytes,DWORD size) {
    if(denyPolicy&&name&&!wcscmp(name,L"NoLockScreen"))return ERROR_ACCESS_DENIED;
    return originalSet(key,name,reserved,type,bytes,size);
}
}

TEST(UninstallKeepsItsProgramsDataAndRetryEntryWhenStoppingOrRestoringFails) {
    namespace fs=std::filesystem;
    const auto registry=L"Software\\Vesper-Uninstall-Test-"+animelogon::RandomHex(8);
    HKEY sandbox=nullptr;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER,registry.c_str(),0,nullptr,0,KEY_ALL_ACCESS,nullptr,&sandbox,nullptr)==ERROR_SUCCESS);
    if(!sandbox)return;
    const DWORD redirected=RegOverridePredefKey(HKEY_LOCAL_MACHINE,sandbox);
    CHECK(redirected==ERROR_SUCCESS);
    if(redirected==ERROR_SUCCESS) {
        wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
        const auto previous=animelogon::paths::Sandbox();
        for(bool keepData:{false,true})for(bool stopFails:{false,true}) {
            const auto root=fs::path(temp)/(L"Vesper-uninstall-test-"+animelogon::RandomHex(8));
            animelogon::paths::UseSandbox(root.wstring());
            const auto installed=root/L"installed";
            fs::create_directories(installed);
            shortcuts=(root/L"shortcuts").wstring();fs::create_directories(shortcuts);
            fs::create_directories(animelogon::paths::DataDir());
            {std::ofstream file(installed/L"uninstall.exe");file<<"retry program";}
            {std::ofstream file(installed/L"vesper.exe");file<<"application";}
            const auto data=fs::path(animelogon::paths::DataDir())/L"user-content.txt";
            {std::ofstream file(data);file<<"preserve data until restore completes";}
            CHECK(animelogon::machine::WriteInstallRecord(installed.wstring())==ERROR_SUCCESS);
            HKEY entry=nullptr,journal=nullptr;
            const wchar_t *uninstall=L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Vesper";
            CHECK(RegCreateKeyExW(HKEY_LOCAL_MACHINE,uninstall,0,nullptr,0,KEY_ALL_ACCESS,nullptr,&entry,nullptr)==ERROR_SUCCESS);
            if(entry) {
                const wchar_t text[]=L"retry entry";
                RegSetValueExW(entry,L"UninstallString",0,REG_SZ,reinterpret_cast<const BYTE *>(text),sizeof(text));
                RegCloseKey(entry);
            }
            CHECK(RegCreateKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Vesper\\Restore",0,nullptr,0,KEY_ALL_ACCESS,nullptr,&journal,nullptr)==ERROR_SUCCESS);
            if(journal) {
                const DWORD original=7,recorded=1;
                RegSetValueExW(journal,L"Personalization.NoLockScreen",0,REG_DWORD,reinterpret_cast<const BYTE *>(&original),sizeof(original));
                RegSetValueExW(journal,L"Personalization.NoLockScreen.Recorded",0,REG_DWORD,reinterpret_cast<const BYTE *>(&recorded),sizeof(recorded));
                RegCloseKey(journal);
            }
            {
                check::ImportHook windows("EnumWindows",reinterpret_cast<ULONG_PTR>(&NoWindows));
                check::ImportHook manager("OpenSCManagerW",reinterpret_cast<ULONG_PTR>(&OpenManager));
                check::ImportHook service("OpenServiceW",reinterpret_cast<ULONG_PTR>(&FakeOpenService));
                check::ImportHook close("CloseServiceHandle",reinterpret_cast<ULONG_PTR>(&CloseService));
                check::ImportHook stop("ControlService",reinterpret_cast<ULONG_PTR>(&StopService));
                check::ImportHook remove("DeleteService",reinterpret_cast<ULONG_PTR>(&FakeDeleteService));
                check::ImportHook write("RegSetValueExW",reinterpret_cast<ULONG_PTR>(&DenyPolicyWrite));
                check::ImportHook folders("SHGetKnownFolderPath",reinterpret_cast<ULONG_PTR>(&FakeKnownFolder));
                check::ImportHook notify("SHChangeNotify",reinterpret_cast<ULONG_PTR>(&NoShellNotification));
                const bool isolated=windows&&manager&&service&&close&&stop&&remove&&write;
                CHECK(isolated);
                if(isolated) {
                    originalSet=reinterpret_cast<SetValue>(write.Original());
                    denyStop=stopFails;denyPolicy=true;serviceDeleted=false;
                    const auto result=engine::Uninstall(keepData);
                    CHECK(!result.ok);
                    CHECK(!serviceDeleted);
                    CHECK(animelogon::machine::InstallDir()==installed.wstring());
                    CHECK(fs::exists(installed/L"uninstall.exe")&&fs::exists(installed/L"vesper.exe")&&fs::exists(data));
                    wchar_t text[64]{};DWORD bytes=sizeof(text);
                    CHECK(RegGetValueW(HKEY_LOCAL_MACHINE,uninstall,L"UninstallString",RRF_RT_REG_SZ,nullptr,text,&bytes)==ERROR_SUCCESS);
                    CHECK(std::wstring(text)==L"retry entry");
                    CHECK(folders&&notify);
                    if(folders&&notify) {
                        denyStop=false;denyPolicy=false;
                        const auto retry=engine::Uninstall(keepData);
                        CHECK(retry.ok);
                        CHECK(serviceDeleted);
                        CHECK(animelogon::machine::InstallDir().empty());
                        CHECK(!fs::exists(installed/L"uninstall.exe")&&!fs::exists(installed/L"vesper.exe"));
                        CHECK(fs::exists(data)==keepData);
                        DWORD restored=0,count=sizeof(restored);
                        CHECK(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Policies\\Microsoft\\Windows\\Personalization",
                            L"NoLockScreen",RRF_RT_REG_DWORD,nullptr,&restored,&count)==ERROR_SUCCESS);
                        CHECK(restored==7);
                        CHECK(engine::Uninstall(keepData).ok);
                    }
                }
            }
            animelogon::paths::UseSandbox(previous);
            fs::remove_all(root);
        }
        CHECK(RegOverridePredefKey(HKEY_LOCAL_MACHINE,nullptr)==ERROR_SUCCESS);
    }
    RegCloseKey(sandbox);RegDeleteTreeW(HKEY_CURRENT_USER,registry.c_str());
}
