// Exercises the production network/download path. Never launches an installer.
#include "updates.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include <cstdio>
#include <filesystem>

int wmain(int argc,wchar_t **argv) {
    if(argc!=2&&argc!=3&&argc!=4)return 2;
    const bool cancelDownload=argc==4&&std::wstring(argv[3])==L"--cancel-download";
    if(argc==4&&!cancelDownload)return 2;
    if(argc>=3)animelogon::paths::UseSandbox(std::filesystem::absolute(argv[2]).wstring());
    std::atomic<bool> cancel{false};std::wstring why;
    app::updates::Release release;
    if(!app::updates::Check(argv[1],&release,cancel,&why)) {
        std::printf("FAIL: %s\n",animelogon::ToUtf8(why).c_str());return 1;
    }
    if(release.version.empty()){std::puts("CURRENT");return 0;}
    std::printf("AVAILABLE version=%s bytes=%llu sha256=%s\n",animelogon::ToUtf8(release.version).c_str(),
        static_cast<unsigned long long>(release.bytes),animelogon::ToUtf8(release.sha256).c_str());
    if(argc>=3) {
        auto package=app::updates::Download(release,cancel,[&](int percent){
            if(cancelDownload&&percent>=1)cancel=true;
            if(percent%25==0)std::printf("download=%d%%\n",percent);
        },&why);
        if(cancelDownload) {
            const auto folder=std::filesystem::path(animelogon::paths::UserDataDir())/L"updates";
            if(package||!cancel||(!std::filesystem::is_empty(folder)))return 1;
            std::puts("PASS: cancelled a real partial download and removed the incomplete installer");
            return 0;
        }
        if(!package){std::printf("FAIL: %s\n",animelogon::ToUtf8(why).c_str());return 1;}
        std::puts("PASS: downloaded and verified the published installer without executing it");
    }
    return 0;
}
