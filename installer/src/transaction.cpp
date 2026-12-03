#include "transaction.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/sha256.h"
#include "animelogon/text.h"
#include <filesystem>
#include <sstream>

namespace engine {
namespace {
using namespace animelogon;
bool SafeName(const std::wstring &name) {
    return !name.empty() && paths::IsPlainAbsolute(L"C:\\"+name) && name.find_first_of(L"\r\n")==name.npos;
}
DWORD Directory(const std::wstring &path) {
    if (!paths::Sandbox().empty() && paths::IsWithin(path,paths::Sandbox()))
        return paths::CreateDirectories(path)?ERROR_SUCCESS:ERROR_CANNOT_MAKE;
    return secure::SecureDirectory(path);
}
DWORD Copy(const std::wstring &source,const std::wstring &target) {
    std::wstring why;
    HANDLE input=secure::OpenPlainFile(source,&why);
    if (input==INVALID_HANDLE_VALUE) return GetLastError();
    const bool sandbox=!paths::Sandbox().empty() && paths::IsWithin(target,paths::Sandbox());
    const auto copy=[&] {
        if (!sandbox) return secure::CopyInto(input,target);
        // Test sandboxes have the current user as owner, just like the existing plain store tests.
        std::vector<uint8_t> bytes;
        if (!secure::ReadFileBytes(source,&bytes,512u*1024*1024)) return DWORD(ERROR_READ_FAULT);
        return secure::WriteBytes(target,bytes.data(),bytes.size(),L"D:P(A;;FA;;;OW)");
    };
    DWORD result=copy();
    if (result==ERROR_SHARING_VIOLATION || result==ERROR_ACCESS_DENIED) {
        const auto aside=target+L"."+RandomHex(8)+L".old";
        if (MoveFileExW(target.c_str(),aside.c_str(),0)) {
            LARGE_INTEGER zero{};SetFilePointerEx(input,zero,nullptr,FILE_BEGIN);
            result=copy();
            if (result==ERROR_SUCCESS) MoveFileExW(aside.c_str(),nullptr,MOVEFILE_DELAY_UNTIL_REBOOT);
            else MoveFileExW(aside.c_str(),target.c_str(),0);
        }
    }
    CloseHandle(input);
    return result;
}
}
DWORD FileTransaction::Recover(const std::function<DWORD()> &before,
                               const std::function<DWORD(const std::wstring &)> &after) {
    const auto manifest=backup_+L"\\pending.txt";
    if (GetFileAttributesW(backup_.c_str())==INVALID_FILE_ATTRIBUTES) {
        const DWORD error=GetLastError();
        return error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : error;
    }
    std::wstring why;
    if (!secure::IsTrustedDirectory(backup_,&why)) return ERROR_ACCESS_DENIED;
    const auto complete=backup_+L"\\complete";
    if (GetFileAttributesW(complete.c_str())!=INVALID_FILE_ATTRIBUTES) {
        std::vector<uint8_t> marker;
        if (!secure::IsTrusted(complete,&why) || !secure::ReadFileBytes(complete,&marker,1) ||
            marker.size()!=1 || marker.front()!='1') return ERROR_INVALID_DATA;
        // Retire the journal before deleting the completion marker or backup files.
        if (!DeleteFileW(manifest.c_str())) {
            const DWORD error=GetLastError();
            if (error!=ERROR_FILE_NOT_FOUND) return error;
        }
        return secure::RemoveTree(backup_);
    }
    const DWORD markerError=GetLastError();
    if (markerError!=ERROR_FILE_NOT_FOUND) return markerError;
    if (GetFileAttributesW(manifest.c_str())==INVALID_FILE_ATTRIBUTES) {
        const DWORD error=GetLastError();
        return error==ERROR_FILE_NOT_FOUND ? secure::RemoveTree(backup_) : error;
    }
    std::vector<uint8_t> bytes;
    if (!secure::IsTrusted(manifest,&why) || !secure::ReadFileBytes(manifest,&bytes,1024*1024)) return ERROR_INVALID_DATA;
    if (bytes.empty() || bytes.back()!='\n') return ERROR_INVALID_DATA;
    std::string contents(bytes.begin(),bytes.end());
    if (contents.front()=='#') {
        if (contents.size()<=66 || contents[65]!='\n' ||
            contents.substr(1,64)!=ToUtf8(Sha256Of(contents.data()+66,contents.size()-66))) return ERROR_INVALID_DATA;
        contents.erase(0,66);
    }
    std::wistringstream entries(FromUtf8(contents));
    std::wstring line;
    std::wstring state;
    if (entries.peek()==L'@') {
        std::getline(entries,line);
        state=line.substr(1);
        if (state.empty()) return ERROR_INVALID_DATA;
        if (!after) return ERROR_INVALID_STATE;
    }
    std::vector<std::wstring> files;
    while (std::getline(entries,line)) {
        if (line.size()<2 || line.find(L'\0')!=line.npos || !SafeName(line.substr(1)) ||
            (line[0]!=L'+' && line[0]!=L'-')) return ERROR_INVALID_DATA;
        if (line[0]==L'+' && !secure::IsTrusted(backup_+L"\\files\\"+line.substr(1),&why)) return ERROR_ACCESS_DENIED;
        files.push_back(line);
    }
    if (files.empty()) return ERROR_INVALID_DATA;
    if (before) {
        const DWORD result=before();
        if (result!=ERROR_SUCCESS) return result;
    }
    for (const auto &file:files) {
        const auto name=file.substr(1), target=target_+L"\\"+name;
        DWORD result=ERROR_SUCCESS;
        if (file[0]==L'+') {
            const auto source=backup_+L"\\files\\"+name;
            if (!secure::IsTrusted(source,&why)) return ERROR_ACCESS_DENIED;
            result=Copy(source,target);
        } else if (!DeleteFileW(target.c_str())) {
            result=GetLastError();
            if (result==ERROR_FILE_NOT_FOUND || result==ERROR_PATH_NOT_FOUND) result=ERROR_SUCCESS;
        }
        if (result!=ERROR_SUCCESS) return result;
    }
    // Keep the journal if interrupted during recovery; copying the originals again is safe.
    if (!state.empty()) {
        const DWORD result=after(state);
        if (result!=ERROR_SUCCESS) return result;
    }
    return Commit();
}
DWORD FileTransaction::Begin(const std::vector<const wchar_t *> &files,const std::wstring &state) {
    if (files.empty() || state.find_first_of(L"\r\n")!=state.npos) return ERROR_INVALID_DATA;
    DWORD result=Recover();
    if (result!=ERROR_SUCCESS) return result;
    result=Directory(backup_);
    if (result!=ERROR_SUCCESS) return result;
    std::wstring entries=state.empty()?L"":L"@"+state+L"\n";
    for (const auto *file:files) {
        const std::wstring name=file;
        if (!SafeName(name)) return ERROR_BAD_PATHNAME;
        const auto source=target_+L"\\"+name;
        const DWORD attributes=GetFileAttributesW(source.c_str());
        if (attributes==INVALID_FILE_ATTRIBUTES) {
            const auto error=GetLastError();
            if (error!=ERROR_FILE_NOT_FOUND && error!=ERROR_PATH_NOT_FOUND) return error;
            entries+=L"-"+name+L"\n";
            continue;
        }
        std::wstring why;
        if (!secure::IsTrusted(source,&why)) return ERROR_ACCESS_DENIED;
        const auto destination=backup_+L"\\files\\"+name;
        result=Directory(std::filesystem::path(destination).parent_path().wstring());
        if (result==ERROR_SUCCESS) result=Copy(source,destination);
        if (result!=ERROR_SUCCESS) return result;
        entries+=L"+"+name+L"\n";
    }
    auto text=ToUtf8(entries);
    const auto hash=ToUtf8(Sha256Of(text.data(),text.size()));
    if (hash.size()!=64) return ERROR_INVALID_DATA;
    text="#"+hash+"\n"+text;
    const auto sddl=!paths::Sandbox().empty() && paths::IsWithin(backup_,paths::Sandbox())?
        L"D:P(A;;FA;;;OW)":secure::kFileSddl;
    return secure::WriteBytes(backup_+L"\\pending.txt",text.data(),text.size(),sddl);
}
DWORD FileTransaction::Commit() {
    const char done='1';
    const auto sddl=!paths::Sandbox().empty() && paths::IsWithin(backup_,paths::Sandbox())?
        L"D:P(A;;FA;;;OW)":secure::kFileSddl;
    const DWORD result=secure::WriteBytes(backup_+L"\\complete",&done,1,sddl);
    if (result!=ERROR_SUCCESS) return result;
    // The completion record is already durable. A later Begin can retry directory cleanup.
    if (DeleteFileW((backup_+L"\\pending.txt").c_str())) secure::RemoveTree(backup_);
    return ERROR_SUCCESS;
}
}
