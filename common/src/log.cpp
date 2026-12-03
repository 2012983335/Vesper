#include "animelogon/log.h"

#include <windows.h>
#include <dbghelp.h>
#include <sddl.h>

#include <cstdarg>
#include <cwchar>
#include <cwctype>

#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"

namespace animelogon::log {
namespace {

constexpr unsigned kMaxLines = 20000;
constexpr unsigned kRetryLines = 100;

constexpr ULONGLONG kTrustRecheckMs = 60 * 1000;

SRWLOCK g_lock = SRWLOCK_INIT;
std::wstring *g_path = nullptr;
bool g_counted = false;
unsigned g_lines = 0;
unsigned g_nextCheck = 0;
bool g_privileged = false;
int g_trusted = 0;  // 1 yes, -1 no, 0 not checked yet
ULONGLONG g_trustCheckedAt = 0;

// SYSTEM, or an elevated administrator.
bool IsPrivileged() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    bool privileged = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) &&
                      elevation.TokenIsElevated;
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    if (!privileged && GetTokenInformation(token, TokenUser, user, sizeof(user), &size))
        privileged = IsWellKnownSid(reinterpret_cast<TOKEN_USER *>(user)->User.Sid, WinLocalSystemSid) != FALSE;
    CloseHandle(token);
    return privileged;
}

std::wstring DirOf(const std::wstring &path) {
    const size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

// Called with g_lock held. A privileged process writes only into a directory no other
// account can change. Checked once, then at most once a minute while it fails; the
// debugger hears about the first refusal, not every line.
bool MayWriteLocked() {
    if (!g_privileged || g_trusted > 0) return true;
    const ULONGLONG now = GetTickCount64();
    if (g_trusted < 0 && now - g_trustCheckedAt < kTrustRecheckMs) return false;
    g_trustCheckedAt = now;
    std::wstring why;
    const bool ok = secure::IsTrustedDirectory(DirOf(*g_path), &why);
    if (!ok && g_trusted == 0)
        OutputDebugStringW((L"Vesper: not logging to " + *g_path + L": its directory " + why + L"\r\n").c_str());
    g_trusted = ok ? 1 : -1;
    return ok;
}

// The log file itself, refusing a link in its place.
HANDLE OpenLogFile(const wchar_t *path, DWORD access, DWORD disposition) {
    HANDLE h = CreateFileW(path, access | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, disposition, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return h;
    BY_HANDLE_FILE_INFORMATION fi{};
    if (!GetFileInformationByHandle(h, &fi) ||
        (fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) || fi.nNumberOfLinks != 1) {
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }
    return h;
}

unsigned CountNewlines(const char *p, DWORD n) {
    unsigned c = 0;
    for (DWORD i = 0; i < n; ++i)
        if (p[i] == '\n') ++c;
    return c;
}

unsigned CountLines(const wchar_t *path) {
    HANDLE h = OpenLogFile(path, GENERIC_READ, OPEN_EXISTING);
    if (h == INVALID_HANDLE_VALUE) return 0;
    char buf[8192];
    unsigned lines = 0;
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof(buf), &got, nullptr) && got) lines += CountNewlines(buf, got);
    CloseHandle(h);
    return lines;
}

// Called with g_lock held. Several processes may share one file, so a full count is
// re-read from disk before rotating.
void AppendLocked(const std::string &bytes) {
    if (!g_path || !MayWriteLocked()) return;
    const wchar_t *path = g_path->c_str();
    if (!g_counted) {
        g_lines = CountLines(path);
        g_counted = true;
    }
    const unsigned threshold = g_nextCheck ? g_nextCheck : kMaxLines;
    if (g_lines >= threshold) {
        const unsigned actual = CountLines(path);
        const std::wstring previous = *g_path + L".1";
        if (actual < kMaxLines) {
            g_lines = actual;
            g_nextCheck = 0;
        } else if (MoveFileExW(path, previous.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            g_lines = 0;
            g_nextCheck = 0;
        } else {
            g_lines = actual;
            g_nextCheck = actual + kRetryLines;
        }
    }
    HANDLE h = OpenLogFile(path, FILE_APPEND_DATA, OPEN_ALWAYS);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    if (WriteFile(h, bytes.data(), (DWORD)bytes.size(), &written, nullptr))
        g_lines += CountNewlines(bytes.data(), written);
    CloseHandle(h);
}

std::string FormatLine(const wchar_t *format, va_list args) {
    const std::wstring body = Redact(FormatV(format, args));
    SYSTEMTIME st;
    GetLocalTime(&st);
    const std::wstring line =
        Format(L"%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] %s\r\n", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, GetCurrentProcessId(),
               body.c_str());
    OutputDebugStringW(line.c_str());
    return ToUtf8(line);
}

}  // namespace

std::wstring Redact(std::wstring text) {
    auto lower=[](std::wstring value) {for(auto &letter:value)letter=static_cast<wchar_t>(towlower(letter));return value;};
    for (const auto *scheme:{L"https://",L"http://"}) {
        size_t at=0;
        while ((at=lower(text).find(scheme,at))!=text.npos) {
            const auto end=text.find_first_of(L" \t\r\n\"'<>\u3000",at);
            text.replace(at,end==text.npos?text.size()-at:end-at,L"[URL redacted]");
            at+=14;
        }
    }
    for (const auto *key:{L"apikey",L"api_key",L"access_token",L"authorization",L"password",L"token"}) {
        size_t at=0;
        while ((at=lower(text).find(key,at))!=text.npos) {
            if (at && (iswalnum(text[at-1]) || text[at-1]==L'_')) {++at;continue;}
            size_t endKey=at+wcslen(key);
            if (at && endKey<text.size() && (text[at-1]==L'"' || text[at-1]==L'\'') && text[endKey]==text[at-1]) ++endKey;
            const auto separator=text.find_first_not_of(L" \t",endKey);
            if (separator==text.npos || (text[separator]!=L'=' && text[separator]!=L':')) {++at;continue;}
            const auto end=text.find_first_of(L"\r\n",separator+1);
            text.replace(separator+1,end==text.npos?text.size()-separator-1:end-separator-1,L" [redacted]");
            at=separator+12;
        }
    }
    return text;
}

void Open(const std::wstring &path) {
    // The machine log directory is the installer's to create: made here by a privileged
    // process, it would get whatever its parent hands down.
    const bool privileged = IsPrivileged();
    if (!privileged) paths::CreateDirectories(DirOf(path));
    AcquireSRWLockExclusive(&g_lock);
    if (!g_path) g_path = new std::wstring();
    *g_path = path;
    g_counted = false;
    g_nextCheck = 0;
    g_privileged = privileged;
    g_trusted = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

void RecordCrash(EXCEPTION_POINTERS *e) {
    const auto *r=e?e->ExceptionRecord:nullptr;
    TryWrite(L"CRASH: exception=0x%08lX address=%p thread=%lu",r?r->ExceptionCode:0,r?r->ExceptionAddress:nullptr,GetCurrentThreadId());
    // One bounded, access-restricted dump per log. It is not included in diagnostic JSON.
    if (!TryAcquireSRWLockExclusive(&g_lock)) return;
    const auto path=g_path && !g_path->empty() && MayWriteLocked() ? *g_path+L".dmp" : std::wstring{};
    ReleaseSRWLockExclusive(&g_lock);
    if (path.empty()) return;
    HMODULE module=LoadLibraryExW(L"dbghelp.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return;
    using Dump=BOOL (WINAPI *)(HANDLE,DWORD,HANDLE,MINIDUMP_TYPE,
        PMINIDUMP_EXCEPTION_INFORMATION,PMINIDUMP_USER_STREAM_INFORMATION,PMINIDUMP_CALLBACK_INFORMATION);
    const auto write=reinterpret_cast<Dump>(GetProcAddress(module,"MiniDumpWriteDump"));
    PSECURITY_DESCRIPTOR descriptor=nullptr;
    if (write && ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;SY)(A;;FA;;;OW)",
            SDDL_REVISION_1,&descriptor,nullptr)) {
        SECURITY_ATTRIBUTES access{sizeof(access),descriptor,FALSE};
        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE|WRITE_DAC,0,&access,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (file!=INVALID_HANDLE_VALUE) {
            BY_HANDLE_FILE_INFORMATION info{};
            if (GetFileInformationByHandle(file,&info) && info.nNumberOfLinks==1 &&
                !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
                SetKernelObjectSecurity(file,DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,descriptor) &&
                SetEndOfFile(file)) {
                MINIDUMP_EXCEPTION_INFORMATION exception{GetCurrentThreadId(),e,FALSE};
                write(GetCurrentProcess(),GetCurrentProcessId(),file,MiniDumpNormal,e?&exception:nullptr,nullptr,nullptr);
            }
            CloseHandle(file);
        }
        LocalFree(descriptor);
    }
    FreeLibrary(module);
}
namespace { LONG WINAPI Crash(EXCEPTION_POINTERS *e){RecordCrash(e);return EXCEPTION_EXECUTE_HANDLER;} }
void InstallCrashHandler(){SetErrorMode(GetErrorMode()|SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);SetUnhandledExceptionFilter(Crash);}

void Write(const wchar_t *format, ...) {
    va_list args;
    va_start(args, format);
    const std::string line = FormatLine(format, args);
    va_end(args);
    AcquireSRWLockExclusive(&g_lock);
    AppendLocked(line);
    ReleaseSRWLockExclusive(&g_lock);
}

bool TryWrite(const wchar_t *format, ...) {
    va_list args;
    va_start(args, format);
    const std::string line = FormatLine(format, args);
    va_end(args);
    if (!TryAcquireSRWLockExclusive(&g_lock)) return false;
    AppendLocked(line);
    ReleaseSRWLockExclusive(&g_lock);
    return true;
}

}  // namespace animelogon::log
