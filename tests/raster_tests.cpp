#include "check.h"
#include "animelogon/raster.h"
#include "animelogon/live.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include <cstring>
#include <limits>
using namespace animelogon;
namespace {
raster::Frame Sample() {
    raster::Frame frame;
    frame.header.width=2; frame.header.height=1; frame.header.sequence=42;
    wcscpy_s(frame.header.theme,L"default");
    frame.pixels={0,0,128,128,0,255,0,255};
    return frame;
}
}
TEST(RasterRejectsTruncatedOversizedAndInvalidPixels) {
    auto frame=Sample();
    const auto packet=raster::Packet(frame);
    raster::Frame parsed;
    CHECK(raster::Parse(packet.data(),packet.size(),&parsed));
    CHECK(parsed.pixels==frame.pixels && parsed.header.sequence==42);
    CHECK(!raster::Parse(packet.data(),packet.size()-1,&parsed));
    for (int bad=0;bad<7;++bad) {
        auto header=frame.header;
        switch (bad) {
        case 0:header.width=0xffffffff;break;
        case 1:header.slot=(uint32_t)raster::kSlots;break;
        case 2:header.x=std::numeric_limits<double>::quiet_NaN();break;
        case 3:header.theme[32]=L'x';break;
        case 4:header.opacity=256;break;
        case 5:header.version=2;break;
        case 6:header.height=0;break;
        }
        auto corrupt=packet;
        memcpy(corrupt.data(),&header,sizeof(header));
        CHECK(!raster::Parse(corrupt.data(),corrupt.size(),&parsed));
    }
    frame.header.width=frame.header.height=0;frame.pixels.clear();
    CHECK(!raster::Packet(frame).empty());
}
TEST(RasterRelayPreservesAlphaAndRejectsOtherSessionsAndRemovedFrames) {
    const auto previous=paths::Sandbox();
    paths::UseSandbox(L"C:\\VesperRasterTest"); // Local objects: no machine files are touched.
    const auto channel=RandomHex(16);
    raster::Relay relay;
    relay.Reset(channel,123);
    auto frame=Sample();
    CHECK(relay.Write(frame));
    raster::Frame back;
    CHECK(raster::Read(channel,123,0,&back));
    CHECK(back.pixels==frame.pixels && back.header.session==123 && back.header.at);
    CHECK(!raster::Read(channel,124,0,&back));
    CHECK(!raster::Read(L"../../invalid",123,0,&back));
    frame.header.width=frame.header.height=0;frame.pixels.clear();
    CHECK(relay.Write(frame));
    CHECK(!raster::Read(channel,123,0,&back));
    relay.Reset({},0xffffffff);
    CHECK(!raster::Read(channel,123,0,&back));
    paths::UseSandbox(previous);
}
TEST(RasterChannelIsOnlyPublishedInServiceMessages) {
    live::Live message;
    message.raster=RandomHex(16);message.session=12;
    live::Live parsed;
    CHECK(live::Parse(live::Serialize(message,true),&parsed) && parsed.raster==message.raster);
    CHECK(live::Serialize(message,false).find("raster=")==std::string::npos);
    CHECK(!live::Parse("format=1\nraster=../untrusted\n",&parsed));
}
