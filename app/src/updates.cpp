#include "updates.h"
#include "json.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/sha256.h"
#include "animelogon/text.h"
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <vector>
#include <sstream>
#include <cwctype>

namespace app::updates {
namespace {
using namespace animelogon;
constexpr uint64_t kMaxInstallerBytes=512ull*1024*1024;
constexpr wchar_t kDownloadRoot[]=L"https://github.com/2012983335/Vesper/releases/download/";
struct Version {
    std::array<unsigned,3> numbers{};
    std::vector<std::wstring> preview;
};
bool Digits(const std::wstring &text) {
    return !text.empty() && text.find_first_not_of(L"0123456789")==text.npos;
}
bool ParseVersion(std::wstring text,Version *version) {
    if(!text.empty()&&text.front()==L'v')text.erase(0,1);
    const auto dash=text.find(L'-');
    std::wistringstream core(text.substr(0,dash));
    std::wstring part;
    for(auto &number:version->numbers) {
        long long value=0;
        if(!std::getline(core,part,L'.') || !Digits(part) || (part.size()>1&&part.front()==L'0') ||
           !ParseInt(part,&value) || value>65535)return false;
        number=static_cast<unsigned>(value);
    }
    if(std::getline(core,part,L'.') || (!text.empty()&&text.back()==L'.'))return false;
    if(dash!=text.npos) {
        const auto suffix=text.substr(dash+1);
        if(suffix.empty()||suffix.back()==L'.')return false;
        std::wistringstream preview(suffix);
        while(std::getline(preview,part,L'.')) {
            if(part.empty()||part.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-")!=part.npos ||
               (Digits(part)&&part.size()>1&&part.front()==L'0'))return false;
            version->preview.push_back(part);
        }
    }
    return true;
}
std::wstring Lower(std::wstring value) {
    for(auto &letter:value)letter=static_cast<wchar_t>(towlower(letter));
    return value;
}
bool Fail(std::wstring *error,const std::wstring &message) {
    if(error)*error=message;
    return false;
}
struct Internet {
    HINTERNET handle=nullptr;
    ~Internet(){if(handle)WinHttpCloseHandle(handle);}
};
bool Fetch(const std::wstring &url,uint64_t limit,const std::atomic<bool> &cancel,
           const std::function<bool(const void *,DWORD)> &write,std::wstring *error) {
    URL_COMPONENTS parts{sizeof(parts)};
    parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=static_cast<DWORD>(-1);
    if(!WinHttpCrackUrl(url.c_str(),0,0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS||parts.nPort!=443)
        return Fail(error,L"Invalid HTTPS update URL");
    const std::wstring host(parts.lpszHostName,parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath,parts.dwUrlPathLength);
    if(parts.dwExtraInfoLength)path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);
    Internet session{WinHttpOpen(L"Vesper-Updater/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if(!session.handle)return Fail(error,L"Cannot open the update network session");
    WinHttpSetTimeouts(session.handle,10000,10000,15000,15000);
    Internet connection{WinHttpConnect(session.handle,host.c_str(),parts.nPort,0)};
    Internet request{connection.handle?WinHttpOpenRequest(connection.handle,L"GET",path.c_str(),nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE):nullptr};
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if(!request.handle||!WinHttpSetOption(request.handle,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects)))
        return Fail(error,L"Cannot create the update request");
    const auto started=GetTickCount64();
    if(cancel)return Fail(error,L"Update cancelled");
    if(!WinHttpSendRequest(request.handle,L"Accept: application/vnd.github+json\r\n",static_cast<DWORD>(-1),
        WINHTTP_NO_REQUEST_DATA,0,0,0)||!WinHttpReceiveResponse(request.handle,nullptr))
        return Fail(error,L"Update request failed ("+std::to_wstring(GetLastError())+L")");
    DWORD status=0,size=sizeof(status);
    if(!WinHttpQueryHeaders(request.handle,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX)||status!=200)
        return Fail(error,L"GitHub HTTP "+std::to_wstring(status));
    std::array<uint8_t,64*1024> buffer{};
    uint64_t total=0;
    for(;;) {
        if(cancel)return Fail(error,L"Update cancelled");
        if(GetTickCount64()-started>300000)return Fail(error,L"Update download timed out");
        DWORD got=0;
        if(!WinHttpReadData(request.handle,buffer.data(),static_cast<DWORD>(buffer.size()),&got))
            return Fail(error,L"Update download failed ("+std::to_wstring(GetLastError())+L")");
        if(!got)return true;
        if(got>limit-total)return Fail(error,L"Update response exceeds its expected size");
        total+=got;
        if(!write(buffer.data(),got))return Fail(error,L"Cannot save the update download");
    }
}
}
bool Newer(const std::wstring &candidate,const std::wstring &current) {
    Version a,b;
    if(!ParseVersion(candidate,&a)||!ParseVersion(current,&b))return false;
    if(a.numbers!=b.numbers)return a.numbers>b.numbers;
    if(a.preview.empty()||b.preview.empty())return !b.preview.empty()&&a.preview.empty();
    for(size_t i=0;i<std::min(a.preview.size(),b.preview.size());++i) {
        const auto &x=a.preview[i],&y=b.preview[i];
        if(x==y)continue;
        const bool nx=Digits(x),ny=Digits(y);
        if(nx&&ny)return x.size()==y.size()?x>y:x.size()>y.size();
        if(nx!=ny)return !nx;
        return x>y;
    }
    return a.preview.size()>b.preview.size();
}
bool SelectRelease(const std::wstring &text,const std::wstring &current,bool arm64,Release *release,std::wstring *error) {
    *release={};
    Version installed;
    json::Value data;
    if(!ParseVersion(current,&installed)||!json::Parse(text,&data)||!data.IsArray())
        return Fail(error,L"Invalid release metadata or installed version");
    bool newerRelease=false;
    for(const auto &item:data.Items()) {
        const auto tag=item[L"tag_name"].Str();
        if(item[L"draft"].Bool() || (installed.preview.empty()&&item[L"prerelease"].Bool()) || !Newer(tag,current))continue;
        newerRelease=true;
        if(!release->version.empty()&&!Newer(tag,release->version))continue;
        const auto version=tag.front()==L'v'?tag.substr(1):tag;
        const auto prefix=L"Vesper-"+version;
        for(const auto &asset:item[L"assets"].Items()) {
            const auto name=asset[L"name"].Str(),url=asset[L"browser_download_url"].Str();
            const auto digest=Lower(asset[L"digest"].Str());
            const double bytes=asset[L"size"].Num();
            if(name!=prefix+L"-setup.exe" && name!=prefix+(arm64?L"-arm64-setup.exe":L"-x64-setup.exe"))continue;
            if(asset[L"state"].Str()!=L"uploaded" || bytes<=0 || bytes>kMaxInstallerBytes ||
               bytes!=static_cast<uint64_t>(bytes) || url!=std::wstring(kDownloadRoot)+tag+L"/"+name ||
               digest.size()!=71 || digest.substr(0,7)!=L"sha256:" ||
               digest.substr(7).find_first_not_of(L"0123456789abcdef")!=digest.npos)continue;
            *release={version,name,url,digest.substr(7),static_cast<uint64_t>(bytes)};
            break;
        }
    }
    if(newerRelease&&release->version.empty())return Fail(error,L"No compatible installer with a SHA-256 digest is available");
    return true;
}
bool Check(const std::wstring &current,Release *release,const std::atomic<bool> &cancel,std::wstring *error) {
    std::string metadata;
    if(!Fetch(L"https://api.github.com/repos/2012983335/Vesper/releases?per_page=100",4u*1024*1024,cancel,
        [&](const void *data,DWORD count){metadata.append(static_cast<const char *>(data),count);return true;},error))return false;
    SYSTEM_INFO system{};GetNativeSystemInfo(&system);
    return SelectRelease(FromUtf8(metadata),current,system.wProcessorArchitecture==PROCESSOR_ARCHITECTURE_ARM64,release,error);
}
Package::~Package() {
    if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
    if(!directory.empty())animelogon::secure::RemoveTree(directory);
}
bool VerifyPackage(const std::wstring &path,const Release &release,HANDLE *lock,std::wstring *error) {
    *lock=INVALID_HANDLE_VALUE;
    HANDLE file=animelogon::secure::OpenPlainFile(path,error);
    if(file==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};
    animelogon::Sha256 hash;
    bool ok=GetFileSizeEx(file,&size) && size.QuadPart>=0 && static_cast<uint64_t>(size.QuadPart)==release.bytes &&
        hash.UpdateFromHandle(file) && hash.Finish()==release.sha256;
    LARGE_INTEGER zero{};DWORD read=0;
    IMAGE_DOS_HEADER dos{};
    if(ok)ok=SetFilePointerEx(file,zero,nullptr,FILE_BEGIN) && ReadFile(file,&dos,sizeof(dos),&read,nullptr) &&
        read==sizeof(dos) && dos.e_magic==IMAGE_DOS_SIGNATURE && dos.e_lfanew>0 && dos.e_lfanew<1024*1024;
    IMAGE_FILE_HEADER header{};DWORD signature=0;
    if(ok) {
        LARGE_INTEGER offset{};offset.QuadPart=dos.e_lfanew;
        ok=SetFilePointerEx(file,offset,nullptr,FILE_BEGIN) && ReadFile(file,&signature,sizeof(signature),&read,nullptr) &&
            read==sizeof(signature) && signature==IMAGE_NT_SIGNATURE && ReadFile(file,&header,sizeof(header),&read,nullptr) &&
            read==sizeof(header);
        SYSTEM_INFO system{};GetNativeSystemInfo(&system);
        bool supported=header.Machine==IMAGE_FILE_MACHINE_AMD64 && system.wProcessorArchitecture==PROCESSOR_ARCHITECTURE_AMD64;
        if(system.wProcessorArchitecture==PROCESSOR_ARCHITECTURE_ARM64) {
            supported=header.Machine==IMAGE_FILE_MACHINE_ARM64;
            if(header.Machine==IMAGE_FILE_MACHINE_AMD64) {
                using Supported=HRESULT (WINAPI *)(USHORT,BOOL *);
                const auto guest=reinterpret_cast<Supported>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"IsWow64GuestMachineSupported"));
                BOOL available=FALSE;
                supported=guest && SUCCEEDED(guest(IMAGE_FILE_MACHINE_AMD64,&available)) && available;
            }
        }
        ok=ok&&supported;
    }
    Version wanted;
    if(ok)ok=ParseVersion(release.version,&wanted);
    DWORD ignored=0;
    DWORD versionSize=ok?GetFileVersionInfoSizeW(path.c_str(),&ignored):0;
    if(versionSize>1024*1024)versionSize=0;
    std::vector<uint8_t> version(versionSize);
    VS_FIXEDFILEINFO *fixed=nullptr;UINT length=0;
    ok=ok && versionSize>0 && GetFileVersionInfoW(path.c_str(),0,versionSize,version.data()) &&
        VerQueryValueW(version.data(),L"\\",reinterpret_cast<void **>(&fixed),&length) &&
        length>=sizeof(*fixed) && fixed->dwSignature==0xfeef04bd &&
        HIWORD(fixed->dwProductVersionMS)==wanted.numbers[0] && LOWORD(fixed->dwProductVersionMS)==wanted.numbers[1] &&
        HIWORD(fixed->dwProductVersionLS)==wanted.numbers[2];
    wchar_t *product=nullptr;
    if(ok)ok=VerQueryValueW(version.data(),L"\\StringFileInfo\\040904b0\\ProductVersion",
        reinterpret_cast<void **>(&product),&length) && product && length>0 && product[length-1]==0 &&
        std::wstring(product,length-1)==release.version;
    if(!ok){CloseHandle(file);return Fail(error,L"Installer size, SHA-256 or product version does not match the GitHub release");}
    *lock=file;
    return true;
}
std::unique_ptr<Package> Download(const Release &release,const std::atomic<bool> &cancel,
    const std::function<void(int)> &progress,std::wstring *error) {
    if(release.bytes==0||release.bytes>kMaxInstallerBytes||release.url.rfind(kDownloadRoot,0)!=0){
        Fail(error,L"Invalid update download");return {};
    }
    auto package=std::make_unique<Package>();
    package->directory=animelogon::paths::UserDataDir()+L"\\updates\\download-"+animelogon::RandomHex(12);
    package->path=package->directory+L"\\setup.exe";
    if(!animelogon::paths::CreateDirectories(package->directory)){Fail(error,L"Cannot create the update folder");return {};}
    HANDLE output=CreateFileW(package->path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(output==INVALID_HANDLE_VALUE){Fail(error,L"Cannot create the update file");return {};}
    uint64_t received=0;int previous=-1;
    bool ok=Fetch(release.url,release.bytes,cancel,[&](const void *data,DWORD count) {
        DWORD written=0;
        if(!WriteFile(output,data,count,&written,nullptr)||written!=count)return false;
        received+=count;
        const int percent=static_cast<int>(received*100/release.bytes);
        if(percent!=previous){previous=percent;progress(percent);}
        return true;
    },error);
    if(ok)ok=received==release.bytes && FlushFileBuffers(output);
    CloseHandle(output);
    if(!ok){if(error->empty())*error=L"Incomplete update download";return {};}
    if(!VerifyPackage(package->path,release,&package->lock,error))return {};
    return package;
}
}
