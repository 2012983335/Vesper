#pragma once
#include <windows.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace rainmeter {
// One user-session Rainmeter instance, addressed by PID rather than its global window name.
// Keep the session alive while its frames or input are needed. Closing it kills its own children.
struct Frame {
    uint32_t width = 0, height = 0, sequence = 0, opacity = 255;
    int32_t x = 0, y = 0;
    std::vector<uint8_t> bgra;
};
class Runtime {
public:
    Runtime() = default;
    ~Runtime();
    Runtime(const Runtime &) = delete;
    Runtime &operator=(const Runtime &) = delete;
    bool Start(const std::wstring &executable, const std::wstring &settings, std::wstring *error, const std::function<bool()> &keepGoing = {});
    bool Command(const std::wstring &bang);
    std::vector<HWND> Windows() const;
    HWND SkinWindow(const std::wstring &config,const std::wstring &variant) const;
    bool Running() const;
    bool Responsive() const;
    bool HasScriptErrorDialog() const;
    DWORD ExitCode() const;
    bool ReadFrame(HWND window, Frame *frame) const;
    void Stop();
private:
    HANDLE job_ = nullptr, process_ = nullptr;
    DWORD pid_ = 0;
    HWND control_ = nullptr;
    std::wstring framePrefix_;
};
}
