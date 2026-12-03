#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>
namespace engine {
// The on-disk journal survives installer termination and is recovered before the next update.
class FileTransaction {
public:
    explicit FileTransaction(std::wstring target) : target_(std::move(target)), backup_(target_+L"\\upgrade-rollback") {}
    DWORD Begin(const std::vector<const wchar_t *> &files, const std::wstring &state = {});
    DWORD Recover(const std::function<DWORD()> &before = {},
                  const std::function<DWORD(const std::wstring &)> &after = {});
    DWORD Commit();
private:
    std::wstring target_,backup_;
};
}
