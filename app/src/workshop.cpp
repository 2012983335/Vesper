#include "workshop.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwctype>

#include "animelogon/secure.h"
#include "animelogon/text.h"
#include "animelogon/scene.h"
#include "animelogon/log.h"

#include "json.h"
#include "steam_library.h"

using namespace animelogon;
using app::steam_library::Canonical;

namespace app::workshop {

namespace {

constexpr size_t kMaxProjectBytes = 1024 * 1024;

// Wallpaper Engine's app id on Steam, the name of its folder of Workshop downloads.
constexpr uint32_t kAppId = 431960;
constexpr wchar_t kMine[] = L"\\steamapps\\common\\wallpaper_engine\\projects\\myprojects";

// What Wallpaper Engine plays as a video wallpaper, and what it saves previews as.
const wchar_t *const kVideoExtensions[] = {L"mp4", L"m4v", L"webm", L"mkv", L"mov", L"avi", L"wmv"};
const wchar_t *const kPictureExtensions[] = {L"jpg", L"jpeg", L"png", L"gif", L"webp", L"bmp"};
const wchar_t *const kWebExtensions[] = {L"html",L"htm"};

std::wstring Lower(std::wstring text) {
    for (wchar_t &c : text) c = (wchar_t)std::towlower(c);
    return text;
}

template <size_t N>
bool HasExtension(const std::wstring &name, const wchar_t *const (&list)[N]) {
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    const std::wstring ext = Lower(name.substr(dot + 1));
    for (const wchar_t *e : list)
        if (ext == e) return true;
    return false;
}

// A file name with no way out of the directory it is in: no separators, no drive, not . or ..
bool PlainName(const std::wstring &name) {
    if (name.empty() || name == L"." || name == L".." || name.size() > 255) return false;
    for (wchar_t c : name)
        if (c < 0x20 || c == L'\\' || c == L'/' || c == L':') return false;
    return true;
}

// One line of text: control characters (a title may hold line breaks) become spaces.
std::wstring OneLine(const std::wstring &text) {
    std::wstring out;
    for (wchar_t c : text) out += (c < 0x20 || c == 0x7F) ? L' ' : c;
    return std::wstring(Trim(out));
}

bool IsDirectory(const std::wstring &path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// A file's size, or false when it is not a file.
bool FileSize(const std::wstring &path, uint64_t *bytes) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    *bytes = ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    return true;
}
uint64_t FolderBytes(const std::wstring &path,int depth=0) {
    if(depth>32)return 0;
    WIN32_FIND_DATAW data{};HANDLE find=FindFirstFileW((path+L"\\*").c_str(),&data);if(find==INVALID_HANDLE_VALUE)return 0;
    uint64_t bytes=0;
    do {const std::wstring name=data.cFileName;if(name==L"."||name==L".."||(data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        bytes+=(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?FolderBytes(path+L"\\"+name,depth+1):((uint64_t)data.nFileSizeHigh<<32)|data.nFileSizeLow;
    }while(FindNextFileW(find,&data));FindClose(find);return bytes;
}

}  // namespace

std::vector<Folder> FoldersUnder(const std::vector<std::wstring> &libraries) {
    std::vector<Folder> folders;
    std::vector<std::wstring> seen;
    auto add = [&](const std::wstring &path, Source source) {
        const std::wstring key = Lower(Canonical(path));
        if (std::find(seen.begin(), seen.end(), key) != seen.end() || !IsDirectory(path)) return;
        seen.push_back(key);
        folders.push_back({Canonical(path), source});
    };
    for (const std::wstring &library : libraries) {
        const std::wstring root = Canonical(library);
        add(steam_library::WorkshopContentPath(root, kAppId), Source::Workshop);
        add(root + kMine, Source::Mine);
    }
    return folders;
}

bool ReadProject(std::string_view text, const std::wstring &dir, Item *item, bool *project) {
    *project = false;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        text.remove_prefix(3);
    json::Value v;
    if (!json::Parse(FromUtf8(text), &v) || !v.IsObject()) return false;
    *project = true;
    // Wallpaper Engine writes the type with varying capitalization.
    const auto kind=Lower(v[L"type"].Str());
    if (kind != L"video" && kind != L"web" && kind != L"scene") return false;
    const std::wstring video = v[L"file"].Str();
    if (kind==L"video" ? !PlainName(video) || !HasExtension(video,kVideoExtensions) : kind==L"web" ?
        !scene::IsWebAssetName(L"web/"+video) || !HasExtension(video,kWebExtensions) : !PlainName(video)) return false;
    const std::wstring preview = v[L"preview"].Str();
    item->dir = dir;
    item->video = kind==L"video" ? video : L"project.json";
    item->kind = kind;
    item->preview = PlainName(preview) && HasExtension(preview, kPictureExtensions) ? preview : L"";
    item->title = OneLine(v[L"title"].Str());
    if (item->title.empty()) item->title = dir;
    return true;
}

Found Scan(const std::vector<Folder> &folders) {
    Found found;
    found.folders = folders;
    for (size_t f = 0; f < folders.size(); ++f) {
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileExW((folders[f].path + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                       nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) continue;
        do {
            const std::wstring dir = fd.cFileName;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dir == L"." || dir == L"..") continue;
            const std::wstring at = folders[f].path + L"\\" + dir;
            std::vector<uint8_t> bytes;
            if (!secure::ReadFileBytes(at + L"\\project.json", &bytes, kMaxProjectBytes)) continue;
            Item item;
            bool project = false;
            if (!ReadProject(std::string_view((const char *)bytes.data(), bytes.size()), dir, &item, &project)) {
                if (project) ++found.others;
                continue;
            }
            // Wallpaper Engine shows a project whose files are still downloading; it cannot be imported yet.
            if (item.kind==L"scene") {
                if (!FileSize(at+L"\\scene.pkg",&item.bytes) || !item.bytes) continue;
            } else if (!FileSize(at + L"\\" + item.video, &item.bytes) || item.bytes == 0) continue;
            if(item.kind==L"web"||item.kind==L"scene")item.bytes=std::max(item.bytes,FolderBytes(at));
            uint64_t ignored = 0;
            if (!item.preview.empty() && !FileSize(at + L"\\" + item.preview, &ignored)) item.preview.clear();
            item.folder = f;
            item.id = std::to_wstring(f) + L"/" + dir;
            found.videos.push_back(std::move(item));
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    std::stable_sort(found.videos.begin(), found.videos.end(), [](const Item &a, const Item &b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.title.c_str(), -1,
                               b.title.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return found;
}

std::vector<Folder> Folders() { return FoldersUnder(steam_library::Libraries()); }

}  // namespace app::workshop

namespace app::workshop {
static std::wstring EngineExecutable() {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return {};
    PROCESSENTRY32W entry{sizeof(entry)};
    std::wstring executable;
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    for (BOOL next = Process32FirstW(snapshot, &entry); next; next = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile,L"wallpaper64.exe") && _wcsicmp(entry.szExeFile,L"wallpaper32.exe")) continue;
        DWORD owner = 0;
        if (!ProcessIdToSessionId(entry.th32ProcessID,&owner) || owner != session) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);
        wchar_t name[32768]{}; DWORD length = (DWORD)std::size(name);
        if (process && QueryFullProcessImageNameW(process,0,name,&length)) executable.assign(name,length);
        if (process) CloseHandle(process);
        if (!executable.empty()) break;
    }
    CloseHandle(snapshot);
    return executable;
}
std::wstring CurrentWallpaper(int monitor) {
    const auto executable=EngineExecutable();
    if(executable.empty())return {};
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read,&write,&sa,0)) return {};
    SetHandleInformation(read,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdOutput = write; startup.hStdError = write;
    PROCESS_INFORMATION process{};
    std::wstring args = L"\""+executable+L"\" -control getWallpaper";
    if (monitor >= 0) args += L" -monitor "+std::to_wstring(monitor);
    const bool launched = CreateProcessW(executable.c_str(),args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process) != FALSE;
    CloseHandle(write);
    std::string output;
    if (launched) {
        if (WaitForSingleObject(process.hProcess,3000) == WAIT_OBJECT_0) {
            DWORD available = 0, count = 0;
            char bytes[4096];
            while (output.size() < 32768 && PeekNamedPipe(read,nullptr,0,nullptr,&available,nullptr) && available) {
                if (!ReadFile(read,bytes,std::min<DWORD>(available,sizeof(bytes)),&count,nullptr) || !count) break;
                output.append(bytes,count);
            }
        } else TerminateProcess(process.hProcess,1);
        CloseHandle(process.hThread); CloseHandle(process.hProcess);
    }
    CloseHandle(read);
    std::wstring path(Trim(FromUtf8(output)));
    if (path.size() > 1 && path.front() == L'"' && path.back() == L'"') path = path.substr(1,path.size()-2);
    if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::vector<uint8_t> bytes; json::Value config;
        const auto slash = executable.find_last_of(L"/\\");
        const auto file = executable.substr(0,slash+1)+L"config.json";
        wchar_t user[256]{}; DWORD length = (DWORD)std::size(user);
        if (!GetUserNameW(user,&length) || !secure::ReadFileBytes(file,&bytes,16*1024*1024) ||
            !json::Parse(FromUtf8(std::string_view((const char*)bytes.data(),bytes.size())),&config)) return {};
        const auto &selected = config[user][L"general"][L"wallpaperconfig"][L"selectedwallpapers"];
        path = selected[L"Monitor"+std::to_wstring(std::max(0,monitor))][L"file"].Str();
        if (path.empty() && monitor < 0 && selected.Members().size() == 1) path = selected.Members().begin()->second[L"file"].Str();
    }
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    const auto dot = path.find_last_of(L'.');
    const auto extension = dot == std::wstring::npos ? L"" : path.substr(dot);
    if (_wcsicmp(extension.c_str(),L".html") == 0 || _wcsicmp(extension.c_str(),L".htm") == 0 || _wcsicmp(extension.c_str(),L".pkg") == 0) {
        const auto project = path.substr(0,path.find_last_of(L"/\\")+1)+L"project.json";
        if (GetFileAttributesW(project.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
        path = project;
    }
    return path;
}
}

namespace app::workshop {
std::wstring SavedProperties(const std::wstring &source) {
    const auto executable=EngineExecutable();if(executable.empty())return L"{}";
    std::vector<uint8_t> bytes;json::Value config,project;
    const auto path=executable.substr(0,executable.find_last_of(L"/\\")+1)+L"config.json";
    wchar_t user[256]{};DWORD length=(DWORD)std::size(user);
    if(!GetUserNameW(user,&length)||!secure::ReadFileBytes(path,&bytes,16*1024*1024)||!json::Parse(FromUtf8(std::string_view((const char*)bytes.data(),bytes.size())),&config))return L"{}";
    if(!secure::ReadFileBytes(source,&bytes,1024*1024)||!json::Parse(FromUtf8(std::string_view((const char*)bytes.data(),bytes.size())),&project))return L"{}";
    const auto root=Canonical(source.substr(0,source.find_last_of(L"/\\")));
    for(const auto &[file,monitors]:config[user][L"wproperties"].Members()) {
        if(_wcsicmp(Canonical(file.substr(0,file.find_last_of(L"/\\"))).c_str(),root.c_str()))continue;
        const auto &values=monitors[L"Monitor0"].IsObject()?monitors[L"Monitor0"]:monitors.Members().empty()?monitors:monitors.Members().begin()->second;
        json::Writer saved;saved.BeginObject().Key(L"properties").BeginObject();
        for(const auto &[key,value]:values.Members()) {
            if(project[L"general"][L"properties"][key].IsNull())continue;
            if(value.IsString()||value.IsBool()||value.IsNumber())saved.Key(key).Write(value);
        }
        saved.EndObject().Key(L"storage").BeginObject().EndObject().EndObject();
        ALOG(L"wallpaper: retained saved Wallpaper Engine properties");return saved.text();
    }
    return L"{}";
}
}
