#pragma once
#include <string>
#include <functional>
namespace rainmeter {
struct PreparedSkin {
    std::wstring engine, settings, config, variant, source;
};
bool PrepareSkin(const std::wstring &engineDirectory, const std::wstring &skinFile,
                 const std::wstring &packageRoot, const std::wstring &sessionDirectory,
                 PreparedSkin *prepared, std::wstring *error, const std::function<bool()> &keepGoing = {});
}
