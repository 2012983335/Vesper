// User-session pixels relayed by the authenticated service, never executable skin code.
#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace animelogon::raster {
constexpr uint32_t kMagic = 0x31524656; // VFR1
constexpr size_t kSlots = 16, kPixels = 16 * 1024 * 1024;
struct Header {
    uint32_t magic=kMagic, version=1, slot=0, width=0, height=0, opacity=255, session=0xffffffff, sequence=0;
    uint64_t at=0;
    double x=50, y=50, size=20;
    wchar_t theme[33]{};
};
constexpr size_t kMaxPacket = sizeof(Header)+kPixels;
struct Frame { Header header; std::vector<uint8_t> pixels; };
bool ChannelValid(const std::wstring &channel);
// Zero dimensions is an explicit removal. The service supplies session and time itself.
bool Parse(const void *bytes, size_t length, Frame *out);
std::string Packet(const Frame &frame);

class Relay {
public:
    ~Relay() { Reset({},0xffffffff); }
    void Reset(const std::wstring &channel, DWORD session);
    const std::wstring &channel() const { return channel_; }
    bool Write(const Frame &frame);
private:
    struct Slot { HANDLE mapping=nullptr, mutex=nullptr; void *view=nullptr; };
    std::array<Slot,kSlots> slots_{};
    std::wstring channel_;
    DWORD session_=0xffffffff;
};
// Opens only names supplied by the service's trusted live.ini. Never waits for a writer.
bool Read(const std::wstring &channel, DWORD session, size_t slot, Frame *out, bool *busy=nullptr);
}
