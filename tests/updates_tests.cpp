#include "check.h"
#include "updates.h"
#include "json.h"
#include "animelogon/secure.h"
#include "animelogon/paths.h"
#include "animelogon/sha256.h"
#include "animelogon/text.h"
#include "animelogon/version.h"
#include <filesystem>
#include <fstream>

namespace {
std::wstring Metadata(const std::wstring &version,const std::wstring &url,const std::wstring &name,
                      bool preview=false,const std::wstring &digest=L"sha256:"+std::wstring(64,L'a')) {
    json::Writer w;
    w.BeginArray().BeginObject().Member(L"tag_name",L"v"+version).Member(L"draft",false).Member(L"prerelease",preview)
        .Key(L"assets").BeginArray().BeginObject().Member(L"name",name).Member(L"state",L"uploaded")
        .Member(L"browser_download_url",url).Member(L"digest",digest).Member(L"size",1024)
        .EndObject().EndArray().EndObject().EndArray();
    return w.text();
}
std::wstring Digest(const std::wstring &path) {
    std::wstring why;
    HANDLE file=animelogon::secure::OpenPlainFile(path,&why);
    if(file==INVALID_HANDLE_VALUE)return {};
    animelogon::Sha256 hash;
    const bool read=hash.UpdateFromHandle(file);
    CloseHandle(file);
    return read?hash.Finish():L"";
}
}

TEST(UpdateVersionComparisonPreservesStableAndPreviewOrdering) {
    using app::updates::Newer;
    CHECK(Newer(L"v1.0.10",L"1.0.9"));
    CHECK(!Newer(L"1.0.9",L"1.0.10"));
    CHECK(!Newer(L"1.0.11",L"1.0.11"));
    CHECK(Newer(L"1.0.11",L"1.0.11-beta.10"));
    CHECK(!Newer(L"1.0.11-beta",L"1.0.11"));
    CHECK(Newer(L"1.0.11-beta.10",L"1.0.11-beta.2"));
    CHECK(Newer(L"1.0.11-beta.2",L"1.0.11-beta"));
    CHECK(!Newer(L"1.0.11-beta.01",L"1.0.10"));
    CHECK(!Newer(L"1.0.11.",L"1.0.10"));
    CHECK(!Newer(L"1.0.11.1",L"1.0.10"));
    CHECK(!Newer(L"malformed",L"1.0.10"));
    CHECK(!Newer(L"1.0.11",L"malformed"));
}

TEST(UpdateSelectionRequiresTheMatchingRepositoryArchitectureAndDigest) {
    using namespace app::updates;
    const std::wstring name=L"Vesper-1.0.12-x64-setup.exe";
    const std::wstring url=L"https://github.com/2012983335/Vesper/releases/download/v1.0.12/"+name;
    Release release;std::wstring why;
    CHECK(SelectRelease(Metadata(L"1.0.12",url,name),L"1.0.11",false,&release,&why));
    CHECK(release.version==L"1.0.12" && release.bytes==1024);
    CHECK(SelectRelease(Metadata(L"1.0.12",url,name),L"1.0.13",false,&release,&why));
    CHECK(release.version.empty());
    CHECK(!SelectRelease(Metadata(L"1.0.12",url,name),L"1.0.11",true,&release,&why));
    CHECK(!SelectRelease(Metadata(L"1.0.12",L"https://example.invalid/setup.exe",name),L"1.0.11",false,&release,&why));
    CHECK(!SelectRelease(Metadata(L"1.0.12",url,name,false,L""),L"1.0.11",false,&release,&why));
    const std::wstring preview=L"Vesper-1.0.12-beta.1-setup.exe";
    const auto previewUrl=L"https://github.com/2012983335/Vesper/releases/download/v1.0.12-beta.1/"+preview;
    CHECK(SelectRelease(Metadata(L"1.0.12-beta.1",previewUrl,preview,true),L"1.0.11",false,&release,&why));
    CHECK(release.version.empty());
    CHECK(SelectRelease(Metadata(L"1.0.12-beta.1",previewUrl,preview,true),L"1.0.12-beta",false,&release,&why));
    CHECK(release.version==L"1.0.12-beta.1");
}

TEST(UpdateInstallerVerificationLocksTheExactPublishedBytesAndVersion) {
    namespace fs=std::filesystem;
    using namespace app::updates;
    const auto source=fs::path(animelogon::FromUtf8(ANIMELOGON_INSTALL_EXE)).make_preferred().wstring();
    Release release;
    release.version=animelogon::FromUtf8(ANIMELOGON_VERSION);
    release.bytes=fs::file_size(source);release.sha256=Digest(source);
    std::wstring why;HANDLE lock=INVALID_HANDLE_VALUE;
    CHECK(VerifyPackage(source,release,&lock,&why));
    if(lock!=INVALID_HANDLE_VALUE) {
        HANDLE writer=CreateFileW(source.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        CHECK(writer==INVALID_HANDLE_VALUE);
        if(writer!=INVALID_HANDLE_VALUE)CloseHandle(writer);
        CloseHandle(lock);
    }
    release.version=L"99.0.0";
    CHECK(!VerifyPackage(source,release,&lock,&why));
    release.version=animelogon::FromUtf8(ANIMELOGON_VERSION);release.sha256.assign(64,L'0');
    CHECK(!VerifyPackage(source,release,&lock,&why));
    release.sha256=Digest(source);++release.bytes;
    CHECK(!VerifyPackage(source,release,&lock,&why));
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    const auto root=fs::path(temp)/(L"Vesper-update-test-"+animelogon::RandomHex(8));
    fs::create_directories(root);
    const auto bad=root/L"setup.exe";
    {std::ofstream file(bad);file<<"partial download";}
    release.bytes=fs::file_size(bad);release.sha256=Digest(bad.wstring());
    CHECK(!VerifyPackage(bad.wstring(),release,&lock,&why));
    fs::remove_all(root);
}

TEST(CancelledUpdateRemovesItsPartialDownloadBeforeAnyInstallation) {
    namespace fs=std::filesystem;
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    const auto root=fs::path(temp)/(L"Vesper-update-cancel-test-"+animelogon::RandomHex(8));
    const auto previous=animelogon::paths::Sandbox();
    animelogon::paths::UseSandbox(root.wstring());
    app::updates::Release release{L"99.0.0",L"Vesper-99.0.0-setup.exe",
        L"https://github.com/2012983335/Vesper/releases/download/v99.0.0/Vesper-99.0.0-setup.exe",std::wstring(64,L'0'),1024};
    std::atomic<bool> cancel{true};std::wstring why;
    CHECK(!app::updates::Download(release,cancel,[](int){},&why));
    const auto downloads=fs::path(animelogon::paths::UserDataDir())/L"updates";
    CHECK(!fs::exists(downloads)||fs::is_empty(downloads));
    animelogon::paths::UseSandbox(previous);
    fs::remove_all(root);
}
