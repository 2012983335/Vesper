#include "animelogon/raster.h"
#include "animelogon/secure.h"
#include "animelogon/theme.h"
#include "animelogon/paths.h"
#include <sddl.h>
#include <cmath>
#include <cstring>

namespace animelogon::raster {
namespace {
bool Valid(const Header &h, size_t length) {
    if (h.magic!=kMagic || h.version!=1 || h.slot>=kSlots || h.width>8192 || h.height>8192 || h.opacity>255 ||
        !std::isfinite(h.x) || h.x<0 || h.x>100 || !std::isfinite(h.y) || h.y<0 || h.y>100 ||
        !std::isfinite(h.size) || h.size<1 || h.size>100 || h.theme[32]) return false;
    const uint64_t pixels=uint64_t(h.width)*h.height*4;
    if (pixels>kPixels || length!=sizeof(Header)+pixels || ((h.width==0)!=(h.height==0))) return false;
    return !h.width || IsThemeId(h.theme);
}
std::wstring Name(const std::wstring &channel, size_t slot) {
    return (paths::Sandbox().empty()?L"Global\\Vesper.Raster.":L"Local\\Vesper.Raster.")+channel+L"."+std::to_wstring(slot);
}
}
bool ChannelValid(const std::wstring &channel) {
    return channel.size()==32 && channel.find_first_not_of(L"0123456789abcdef")==std::wstring::npos;
}
bool Parse(const void *bytes, size_t length, Frame *out) {
    if (!bytes || length<sizeof(Header) || length>kMaxPacket) return false;
    Header header;
    memcpy(&header,bytes,sizeof(header));
    if (!Valid(header,length)) return false;
    Frame result;
    result.header=header;
    const auto *begin=static_cast<const uint8_t*>(bytes)+sizeof(header);
    result.pixels.assign(begin,begin+length-sizeof(header));
    *out=std::move(result);
    return true;
}
std::string Packet(const Frame &frame) {
    if (!Valid(frame.header,sizeof(Header)+frame.pixels.size())) return {};
    std::string packet(sizeof(Header)+frame.pixels.size(),'\0');
    memcpy(packet.data(),&frame.header,sizeof(Header));
    if (!frame.pixels.empty()) memcpy(packet.data()+sizeof(Header),frame.pixels.data(),frame.pixels.size());
    return packet;
}
void Relay::Reset(const std::wstring &channel, DWORD session) {
    for (auto &slot : slots_) {
        if (slot.view) UnmapViewOfFile(slot.view);
        if (slot.mapping) CloseHandle(slot.mapping);
        if (slot.mutex) CloseHandle(slot.mutex);
        slot={};
    }
    channel_=ChannelValid(channel)?channel:L"";
    session_=session;
}
bool Relay::Write(const Frame &frame) {
    if (channel_.empty() || !Valid(frame.header,sizeof(Header)+frame.pixels.size())) return false;
    auto &slot=slots_[frame.header.slot];
    if (!slot.mapping && frame.pixels.empty()) return true;
    if (!slot.mapping) {
        PSECURITY_DESCRIPTOR sd=nullptr;
        // Production relays belong to SYSTEM. A sandbox stays in its own session and uses its user's default ACL.
        if (paths::Sandbox().empty() && !ConvertStringSecurityDescriptorToSecurityDescriptorW(secure::kPrivateFileSddl,SDDL_REVISION_1,&sd,nullptr)) return false;
        SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
        const auto name=Name(channel_,frame.header.slot);
        slot.mutex=CreateMutexW(&sa,FALSE,(name+L".lock").c_str());
        const bool newMutex=slot.mutex && GetLastError()!=ERROR_ALREADY_EXISTS;
        if (newMutex) slot.mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,(DWORD)kMaxPacket,name.c_str());
        const bool newMapping=slot.mapping && GetLastError()!=ERROR_ALREADY_EXISTS;
        LocalFree(sd);
        if (newMapping) slot.view=MapViewOfFile(slot.mapping,FILE_MAP_WRITE,0,0,kMaxPacket);
        if (!slot.view) {
            if (slot.mapping) CloseHandle(slot.mapping);
            if (slot.mutex) CloseHandle(slot.mutex);
            slot={}; return false;
        }
    }
    const DWORD wait=WaitForSingleObject(slot.mutex,0);
    if (wait!=WAIT_OBJECT_0 && wait!=WAIT_ABANDONED) return false;
    Header header=frame.header;
    header.session=session_; header.at=GetTickCount64();
    if (!frame.pixels.empty()) memcpy(static_cast<uint8_t*>(slot.view)+sizeof(Header),frame.pixels.data(),frame.pixels.size());
    memcpy(slot.view,&header,sizeof(header));
    ReleaseMutex(slot.mutex);
    return true;
}
bool Read(const std::wstring &channel, DWORD session, size_t slot, Frame *out, bool *busy) {
    if (busy) *busy=false;
    if (!ChannelValid(channel) || slot>=kSlots) return false;
    const auto name=Name(channel,slot);
    HANDLE mutex=OpenMutexW(SYNCHRONIZE|MUTEX_MODIFY_STATE,FALSE,(name+L".lock").c_str());
    if (!mutex) return false;
    bool ok=false;
    const DWORD wait=WaitForSingleObject(mutex,0);
    if (busy && wait==WAIT_TIMEOUT) *busy=true;
    if (wait==WAIT_OBJECT_0 || wait==WAIT_ABANDONED) {
        HANDLE mapping=OpenFileMappingW(FILE_MAP_READ,FALSE,name.c_str());
        if (mapping) {
            const void *view=MapViewOfFile(mapping,FILE_MAP_READ,0,0,kMaxPacket);
            if (view) {
                Header header;
                memcpy(&header,view,sizeof(header));
                const auto now=GetTickCount64();
                if (header.session==session && header.slot==slot && header.at<=now && now-header.at<=3000 &&
                    header.width && Valid(header,sizeof(Header)+uint64_t(header.width)*header.height*4))
                    ok=Parse(view,sizeof(Header)+size_t(header.width)*header.height*4,out);
                UnmapViewOfFile(view);
            }
            CloseHandle(mapping);
        }
        ReleaseMutex(mutex);
    }
    CloseHandle(mutex);
    return ok;
}
}
