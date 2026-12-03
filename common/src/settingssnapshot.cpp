#include "animelogon/settings.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/sha256.h"
#include "animelogon/text.h"
#include "animelogon/log.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <sstream>

namespace animelogon {
namespace {
struct Snapshot {
    uint64_t generation = 0;
    std::string text;
};
Snapshot ReadSlot(unsigned slot, bool requireTrusted = false) {
    std::vector<uint8_t> bytes;
    const auto path = paths::SettingsPath() + L".snapshot" + std::to_wstring(slot);
    std::wstring why;
    const bool sandbox = !paths::Sandbox().empty() && paths::IsWithin(path,paths::Sandbox());
    if ((requireTrusted && !secure::IsTrusted(path, &why)) ||
        (!sandbox && !secure::IsAdminOwnedFile(path, &why)) ||
        !secure::ReadFileBytes(path, &bytes, kMaxSettingsBytes + 128)) return {};
    // Fixed-width ASCII header: sequence, newline, SHA256, newline, complete INI payload.
    const std::string data(bytes.begin(), bytes.end());
    const auto newline = data.find('\n');
    if (newline != 20 || data.size() < 86 || data[85] != '\n') return {};
    if (data.substr(0,20).find_first_not_of("0123456789") != std::string::npos) return {};
    uint64_t generation = 0;
    for (size_t i=0; i<20; ++i) {
        const unsigned digit = data[i]-'0';
        if (generation > (UINT64_MAX-digit)/10) return {};
        generation = generation*10+digit;
    }
    const auto text = data.substr(86);
    const auto checked=data.substr(0,20)+text;
    if (!generation || text.size()>kMaxSettingsBytes || ToUtf8(Sha256Of(checked.data(),checked.size())) != data.substr(21,64)) return {};
    std::vector<std::wstring> problems;
    ParseSettings(FromUtf8(text), &problems);
    if (!problems.empty()) return {};
    return {generation,text};
}
std::map<std::wstring,std::wstring> Fields(const std::wstring &text) {
    std::map<std::wstring,std::wstring> fields;
    std::wistringstream input(text); std::wstring line;
    while (std::getline(input,line)) {
        if (!line.empty() && line.back()==L'\r') line.pop_back();
        const auto at=line.find(L" = ");
        if (at!=line.npos) fields[line.substr(0,at)]=line.substr(at+3);
    }
    return fields;
}
}
bool ReadSettingsSnapshot(std::vector<uint8_t> *bytes, bool requireTrusted) {
    const auto first=ReadSlot(0,requireTrusted), second=ReadSlot(1,requireTrusted);
    const auto &latest=first.generation>=second.generation?first:second;
    if (!latest.generation) return false;
    bytes->assign(latest.text.begin(),latest.text.end());
    return true;
}
bool CommitSettingsSnapshot(const std::wstring &baseline,const std::wstring &desired,std::wstring *committed) {
    // The installer pre-creates the lock so a missing compatibility mirror cannot stop saves.
    struct Handles {
        HANDLE lock=INVALID_HANDLE_VALUE,main=INVALID_HANDLE_VALUE;
        ~Handles() {
            if(main!=INVALID_HANDLE_VALUE)CloseHandle(main);
            if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
        }
    } handles;
    const auto lockPath=paths::SettingsPath()+L".lock";
    for(unsigned retry=0;retry<20;++retry) {
        handles.lock=CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,
            paths::Sandbox().empty()?OPEN_EXISTING:OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(handles.lock!=INVALID_HANDLE_VALUE || GetLastError()!=ERROR_SHARING_VIOLATION)break;
        Sleep(25);
    }
    const DWORD lockError=GetLastError();
    if(handles.lock==INVALID_HANDLE_VALUE && lockError!=ERROR_FILE_NOT_FOUND && lockError!=ERROR_PATH_NOT_FOUND)return false;
    BY_HANDLE_FILE_INFORMATION info{};
    if(handles.lock!=INVALID_HANDLE_VALUE &&
       (!GetFileInformationByHandle(handles.lock,&info) || info.nNumberOfLinks!=1 ||
        (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))))return false;
    auto &main=handles.main;
    for (unsigned retry=0;retry<20;++retry) {
        main=CreateFileW(paths::SettingsPath().c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (main!=INVALID_HANDLE_VALUE || GetLastError()!=ERROR_SHARING_VIOLATION) break;
        Sleep(25);
    }
    const DWORD mainError=GetLastError();
    if (main==INVALID_HANDLE_VALUE &&
        (handles.lock==INVALID_HANDLE_VALUE || (mainError!=ERROR_FILE_NOT_FOUND && mainError!=ERROR_PATH_NOT_FOUND)))return false;
    if (main!=INVALID_HANDLE_VALUE && (!GetFileInformationByHandle(main,&info) || info.nNumberOfLinks!=1 ||
        (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))))return false;
    const auto first=ReadSlot(0), second=ReadSlot(1);
    const auto &latest=first.generation>=second.generation?first:second;
    std::string current=latest.text;
    if (!latest.generation) {
        LARGE_INTEGER size{}; DWORD read=0;
        if (main==INVALID_HANDLE_VALUE || !GetFileSizeEx(main,&size) || size.QuadPart<0 || size.QuadPart>kMaxSettingsBytes)return false;
        current.resize(static_cast<size_t>(size.QuadPart));
        if (!ReadFile(main,current.data(),static_cast<DWORD>(current.size()),&read,nullptr) || read!=current.size())return false;
    }
    const auto before=Fields(baseline), after=Fields(desired);
    auto merged=Fields(SerializeSettings(ParseSettings(FromUtf8(current))));
    for (const auto &[key,value]:before) if (!after.count(key)) merged.erase(key);
    for (const auto &[key,value]:after) {
        const auto old=before.find(key);
        if (old==before.end() || old->second!=value) merged[key]=value;
    }
    std::wstring combined;
    for (const auto &[key,value]:merged) combined+=key+L" = "+value+L"\r\n";
    std::vector<std::wstring> problems;
    const auto normalized=SerializeSettings(ParseSettings(combined,&problems));
    if (!problems.empty() || latest.generation==UINT64_MAX)return false;
    const auto payload=ToUtf8(normalized);
    const auto sequence=std::to_string(latest.generation+1);
    const auto generation=std::string(20-sequence.size(),'0')+sequence;
    const auto checked=generation+payload;
    const auto hash=ToUtf8(Sha256Of(checked.data(),checked.size()));
    if (hash.size()!=64)return false;
    const auto record=generation+"\n"+hash+"\n"+payload;
    const unsigned slot=first.generation<=second.generation?0:1;
    const auto slotPath=paths::SettingsPath()+L".snapshot"+std::to_wstring(slot);
    HANDLE output=CreateFileW(slotPath.c_str(),GENERIC_WRITE,0,nullptr,paths::Sandbox().empty()?OPEN_EXISTING:OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    DWORD written=0;
    bool ok=output!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(output,&info) && info.nNumberOfLinks==1 &&
        !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY));
    if (ok) ok=WriteFile(output,record.data(),static_cast<DWORD>(record.size()),&written,nullptr) &&
        written==record.size() && SetEndOfFile(output) && FlushFileBuffers(output);
    if (output!=INVALID_HANDLE_VALUE) CloseHandle(output);
    if (ok) {
        LARGE_INTEGER zero{};
        // Keep the conventional INI as a mirror for older tools. The durable slot is authoritative.
        if (main==INVALID_HANDLE_VALUE || !SetFilePointerEx(main,zero,nullptr,FILE_BEGIN) ||
            !WriteFile(main,payload.data(),static_cast<DWORD>(payload.size()),&written,nullptr) ||
            written!=payload.size() || !SetEndOfFile(main) || !FlushFileBuffers(main))
            ALOG(L"settings: snapshot committed; settings.ini mirror will be repaired by the next save");
        *committed=normalized;
    }
    return ok;
}
}
