#include "maintenance.h"
#include "animelogon/paths.h"
#include "animelogon/log.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
#include "animelogon/playlist.h"
#include "animelogon/version.h"
#include <windows.h>
#include <psapi.h>
#include <sstream>
#include <algorithm>
using namespace animelogon;
namespace app::maintenance {
namespace { std::wstring Trim(std::wstring s){auto a=s.find_first_not_of(L" \t\r\n"),b=s.find_last_not_of(L" \t\r\n");return a==s.npos?L"":s.substr(a,b-a+1);} }
std::wstring ConfigJson(const Settings &settings){
    json::Writer w;w.BeginObject().Member(L"app",L"Vesper").Member(L"format",1).Member(L"version",FromUtf8(ANIMELOGON_FILE_VERSION)).Key(L"settings").BeginObject();
    std::wistringstream in(SerializeSettings(settings));std::wstring line;
    while(std::getline(in,line)){auto at=line.find(L'=');if(at==line.npos||line[0]==L'#')continue;w.Member(Trim(line.substr(0,at)),Trim(line.substr(at+1)));}
    w.EndObject().EndObject();return w.text();
}
bool ParseConfig(const std::wstring &text,Settings *settings){
    if(text.size()>kMaxSettingsBytes*4)return false;
    json::Value root;if(!json::Parse(text,&root)||root[L"app"].Str()!=L"Vesper"||root[L"format"].Num()!=1||!root[L"settings"].IsObject())return false;
    std::wstring ini;for(const auto &[key,value]:root[L"settings"].Members()){
        if(!value.IsString()||key.empty()||key.find_first_of(L"\r\n=")!=key.npos||value.Str().find_first_of(L"\r\n")!=std::wstring::npos)return false;
        ini+=key+L" = "+value.Str()+L"\r\n";
    }
    if(ToUtf8(ini).size()>kMaxSettingsBytes||!NamesATheme(ini))return false;
    std::vector<std::wstring> problems;auto parsed=ParseSettings(ini,&problems);if(!problems.empty())return false;
    for(const auto &[id,p]:parsed.playlists)if(!playlist::Valid(p))return false;
    if(!parsed.activePlaylist.empty()&&!parsed.playlists.count(parsed.activePlaylist))return false;
    *settings=std::move(parsed);return true;
}
bool SaveText(const std::wstring &path,const std::wstring &text){
    const auto bytes=ToUtf8(text);HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;const bool ok=WriteFile(file,bytes.data(),(DWORD)bytes.size(),&written,nullptr)&&written==bytes.size();CloseHandle(file);return ok;
}
std::wstring BackupDir(){return paths::UserDataDir()+L"\\Backups";}
std::wstring Backup(const Settings &settings){
    if(!paths::CreateDirectories(BackupDir()))return L"";SYSTEMTIME t{};GetLocalTime(&t);
    const auto path=BackupDir()+L"\\Vesper-"+Format(L"%04u%02u%02u-%02u%02u%02u-",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond)+RandomHex(2)+L".json";
    return SaveText(path,ConfigJson(settings))?path:L"";
}
std::wstring Diagnostics(const Settings &settings){
    json::Writer w;w.BeginObject().Member(L"app",L"Vesper").Member(L"format",1).Member(L"version",FromUtf8(ANIMELOGON_FILE_VERSION));
    SYSTEMTIME t{};GetSystemTime(&t);w.Member(L"createdUtc",Format(L"%04u-%02u-%02uT%02u:%02u:%02uZ",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond));
    wchar_t build[64]{};DWORD size=sizeof(build);RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",L"CurrentBuildNumber",RRF_RT_REG_SZ,nullptr,build,&size);w.Member(L"windowsBuild",build);
    PROCESS_MEMORY_COUNTERS_EX memory{};memory.cb=sizeof(memory);K32GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&memory,sizeof(memory));w.Key(L"processMemory").BeginObject().Key(L"workingSetBytes").Int(memory.WorkingSetSize).Key(L"privateBytes").Int(memory.PrivateUsage).EndObject();
    json::Value config;json::Parse(ConfigJson(settings),&config);w.Key(L"configuration").Write(config);
    w.Key(L"logs").BeginObject();
    std::vector<std::pair<std::wstring,std::wstring>> logs{{L"app",paths::UserDataDir()+L"\\app.log"},{L"app.previous",paths::UserDataDir()+L"\\app.log.1"},{L"launcher",paths::LogPath(L"launcher.log")},{L"overlay",paths::LogPath(L"overlay.log")},{L"install",paths::LogPath(L"install.log")}};
    wchar_t profile[32768]{};GetEnvironmentVariableW(L"USERPROFILE",profile,(DWORD)std::size(profile));
    for(const auto &[name,path]:logs){HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)continue;
        LARGE_INTEGER bytes{};GetFileSizeEx(file,&bytes);const DWORD count=(DWORD)std::min(131072ll,bytes.QuadPart);LARGE_INTEGER at{};at.QuadPart=bytes.QuadPart-count;SetFilePointerEx(file,at,nullptr,FILE_BEGIN);std::string tail(count,'\0');DWORD read=0;ReadFile(file,tail.data(),count,&read,nullptr);CloseHandle(file);tail.resize(read);if(at.QuadPart>0){auto line=tail.find('\n');if(line==tail.npos)tail.clear();else tail.erase(0,line+1);}
        auto text=FromUtf8(tail);if(profile[0])for(size_t pos=0;(pos=text.find(profile,pos))!=text.npos;){text.replace(pos,wcslen(profile),L"%USERPROFILE%");pos+=13;}w.Member(name,log::Redact(text));
    }
    w.EndObject().EndObject();return w.text();
}
}
