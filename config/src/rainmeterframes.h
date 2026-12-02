#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
namespace rainmeter::frames {
constexpr uint32_t kMagic = 0x56524d46, kVersion = 1;
constexpr uint32_t kCapacity = 16 * 1024 * 1024;
struct Header {
    uint32_t magic, version, width, height, bytes, sequence;
    uint64_t window;
    int32_t x, y;
    uint32_t opacity;
};
static_assert(sizeof(Header)==48,"Rainmeter bridge layout must match across x86 and x64");
inline uint32_t WindowId(HWND window) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(window)); }
constexpr size_t kMappingBytes = sizeof(Header) + kCapacity;
inline std::wstring Name(const std::wstring &prefix, HWND window) {
    return L"Local\\Vesper.Rainmeter." + prefix + L"." +
           std::to_wstring(WindowId(window));
}
inline bool ValidPrefix(const std::wstring &prefix) {
    if (prefix.empty() || prefix.size() > 64) return false;
    return prefix.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == std::wstring::npos;
}
}
