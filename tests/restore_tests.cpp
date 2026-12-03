#include "check.h"
#include "winapi_hook.h"
#include "animelogon/machine.h"
#include "animelogon/text.h"
#include <windows.h>
#include <cstring>

namespace {
using DeleteValue = LSTATUS (WINAPI *)(HKEY, LPCWSTR);
DeleteValue originalDelete = nullptr;
HKEY journal = nullptr;
bool unsafeCleanup = false;
bool interruptMarker = false;
LSTATUS WINAPI ObserveDelete(HKEY key, LPCWSTR name) {
    if (interruptMarker && name && wcscmp(name,L"Personalization.NoLockScreen.Recorded")==0)
        return ERROR_ACCESS_DENIED;
    if (name && wcscmp(name, L"Personalization.NoLockScreen") == 0) {
        DWORD recorded = 0, size = sizeof(recorded);
        if (RegQueryValueExW(journal, L"Personalization.NoLockScreen.Recorded", nullptr, nullptr,
                            reinterpret_cast<BYTE *>(&recorded), &size) == ERROR_SUCCESS && recorded)
            unsafeCleanup = true;
    }
    return originalDelete(key, name);
}
}

TEST(WindowsRestoreCommitsCompletionBeforeDeletingTheOriginal) {
    // HKLM is redirected only in this process to a disposable HKCU subtree.
    const auto path = L"Software\\Vesper-Restore-Test-" + animelogon::RandomHex(8);
    HKEY sandbox = nullptr;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &sandbox, nullptr) == ERROR_SUCCESS);
    if (!sandbox) return;
    const auto redirected = RegOverridePredefKey(HKEY_LOCAL_MACHINE, sandbox);
    CHECK(redirected == ERROR_SUCCESS);
    if (redirected == ERROR_SUCCESS) {
        CHECK(RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Vesper\\Restore", 0, nullptr, 0,
                             KEY_ALL_ACCESS, nullptr, &journal, nullptr) == ERROR_SUCCESS);
        if (journal) {
            // Force RegEnumValueW to return ERROR_MORE_DATA on an unrelated journal value.
            const std::wstring longName(600,L'x');
            CHECK(RegSetValueExW(journal,longName.c_str(),0,REG_NONE,nullptr,0)==ERROR_SUCCESS);
            CHECK(animelogon::machine::RestoreSignInBackground()==ERROR_MORE_DATA);
            CHECK(animelogon::machine::SignInBackgroundRestorePending());
            RegDeleteValueW(journal,longName.c_str());
            const DWORD original = 7, recorded = 1;
            RegSetValueExW(journal, L"Personalization.NoLockScreen", 0, REG_DWORD,
                           reinterpret_cast<const BYTE *>(&original), sizeof(original));
            RegSetValueExW(journal, L"Personalization.NoLockScreen.Recorded", 0, REG_BINARY,
                           reinterpret_cast<const BYTE *>(&recorded), sizeof(recorded));
            CHECK(animelogon::machine::RestoreWindowsLockScreen()==ERROR_INVALID_DATA);
            RegSetValueExW(journal, L"Personalization.NoLockScreen.Recorded", 0, REG_DWORD,
                           reinterpret_cast<const BYTE *>(&recorded), sizeof(recorded));
            auto *slot = check::ImportSlot("RegDeleteValueW"); DWORD protection = 0;
            const bool hooked = slot && VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection);
            CHECK(hooked);
            if (hooked) {
                originalDelete = reinterpret_cast<DeleteValue>(*slot);
                unsafeCleanup = false;
                *slot = reinterpret_cast<ULONG_PTR>(&ObserveDelete);
                interruptMarker = true;
                CHECK(animelogon::machine::RestoreWindowsLockScreen() == ERROR_ACCESS_DENIED);
                interruptMarker = false;
                CHECK(animelogon::machine::RestoreWindowsLockScreen() == ERROR_SUCCESS);
                *slot = reinterpret_cast<ULONG_PTR>(originalDelete);
                DWORD ignored = 0; VirtualProtect(slot, sizeof(*slot), protection, &ignored);
                CHECK(!unsafeCleanup);
                CHECK(animelogon::machine::RestoreWindowsLockScreen() == ERROR_SUCCESS);
                HKEY policy = nullptr;
                CHECK(RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\Personalization",
                                    0, KEY_QUERY_VALUE, &policy) == ERROR_SUCCESS);
                if (policy) {
                    DWORD value = 0, size = sizeof(value);
                    CHECK(RegQueryValueExW(policy, L"NoLockScreen", nullptr, nullptr,
                                          reinterpret_cast<BYTE *>(&value), &size) == ERROR_SUCCESS);
                    CHECK(value == original); RegCloseKey(policy);
                }
            }
            RegCloseKey(journal); journal = nullptr;
        }
        CHECK(RegOverridePredefKey(HKEY_LOCAL_MACHINE, nullptr) == ERROR_SUCCESS);
    }
    RegCloseKey(sandbox);
    RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
}
