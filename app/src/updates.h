#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <cstdint>

namespace app::updates {
struct Release {
    std::wstring version,name,url,sha256;
    uint64_t bytes=0;
};
struct Package {
    std::wstring directory,path;
    HANDLE lock=INVALID_HANDLE_VALUE;
    ~Package();
};
bool Newer(const std::wstring &candidate,const std::wstring &current);
bool SelectRelease(const std::wstring &json,const std::wstring &current,bool arm64,Release *release,std::wstring *error);
bool Check(const std::wstring &current,Release *release,const std::atomic<bool> &cancel,std::wstring *error);
// Keeps writers and renames out until the installer has been launched.
bool VerifyPackage(const std::wstring &path,const Release &release,HANDLE *lock,std::wstring *error);
std::unique_ptr<Package> Download(const Release &release,const std::atomic<bool> &cancel,
    const std::function<void(int)> &progress,std::wstring *error);
}
