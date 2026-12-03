#include "check.h"
#include "rainmeterlibrary.h"
#include "rainmeterroles.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
#include <filesystem>
#include <fstream>
TEST(RainmeterHelperWindowsCannotBeSavedAsWidgets) {
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/VisBubble/SettingsWindow/SelectPopup/SelectPopup.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins\\Refract\\Theme\\Choose.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Settings.INI"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/Zappo/Language/Language.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/HUD/Mirror/Replicas/Clock/Slot01/Replica.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/HUD/Jukebox/RuntimeDriver/RuntimeDriver.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/HUD/Editor/Editor.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/HUD/Mirror/Controller/Controller.ini"));
    CHECK(rainmeter::IsAuxiliaryConfig(L"Skins/HUD/Utilities/Bootstrap/ZPosBootstrap.ini"));
    CHECK(!rainmeter::IsAuxiliaryConfig(L"Skins/HUD/Clock/Clock.ini"));
    CHECK(!rainmeter::IsAuxiliaryConfig(L"Skins/Controller/Controller.ini"));
    CHECK(!rainmeter::IsAuxiliaryConfig(L"Skins/System/Driver temperature/Monitor.ini"));
    CHECK(!rainmeter::IsAuxiliaryConfig(L"Skins/Refract/Battery usage/summary.ini"));
    std::wstring id,error;
    CHECK(!app::SaveRainmeterEntry(L"",L"C:\\package\\Skins\\VisBubble\\SettingsWindow\\SelectPopup\\SelectPopup.ini",
        L"C:\\package",L"Helper",L"default",&id,&error));
    CHECK(id.empty() && error.find(L"helper window")!=error.npos);
}
TEST(OriginalSkinBindingsSurviveCopyRenameAndRemovingTheSourceTheme) {
    namespace fs=std::filesystem;
    wchar_t temp[MAX_PATH]{};
    CHECK(GetTempPathW(MAX_PATH,temp)>0);
    const auto root=fs::path(temp)/(L"Vesper-rainmeter-test-"+animelogon::RandomHex(8));
    CHECK(CreateDirectoryW(root.c_str(),nullptr));
    const auto previous=animelogon::paths::Sandbox();
    animelogon::paths::UseSandbox(root.wstring());
    fs::create_directories(root/L"engine");fs::create_directories(root/L"package"/L"Skins"/L"Example");
    // Never executed: the library only copies an engine when storing a suite.
    std::ofstream(root/L"engine"/L"Rainmeter.exe")<<"test fixture";
    const auto ini=root/L"package"/L"Skins"/L"Example"/L"clock.ini";
    std::ofstream(ini)<<"[Rainmeter]\nUpdate=1000\n[Clock]\nMeter=String\nText=Example\n";
    std::wstring id,error;
    CHECK(app::SaveRainmeterEntry((root/L"engine").wstring(),ini.wstring(),(root/L"package").wstring(),L"Example",L"default",&id,&error));
    const auto first=app::RainmeterEntries(L"default");
    CHECK(first.size()==1);
    if (!first.empty()) {
        CHECK(first[0].trusted && first[0].visible);
        const auto manifest=fs::path(first[0].root).parent_path().parent_path()/L"component.ini";
        CHECK(WritePrivateProfileStringW(L"Component",L"Trusted",nullptr,manifest.c_str()));
        const auto legacy=app::RainmeterEntries(L"default");
        CHECK(legacy.size()==1 && !legacy[0].trusted && !legacy[0].visible);
        CHECK(app::PlaceRainmeterEntry(first[0]));
        CHECK(app::CopyRainmeterEntries(L"default",L"aaaaaaaaaaaaaaaa"));
        const auto copies=app::RainmeterEntries(L"aaaaaaaaaaaaaaaa");
        CHECK(copies.size()==1);
        if (!copies.empty()) {
            CHECK(copies[0].id!=id && copies[0].root==first[0].root);
            CHECK(app::RemoveRainmeterEntry(id));
            CHECK(fs::exists(first[0].file));
            CHECK(app::MoveRainmeterEntries(L"aaaaaaaaaaaaaaaa",L"bbbbbbbbbbbbbbbb"));
            CHECK(app::RainmeterEntries(L"aaaaaaaaaaaaaaaa").empty());
            auto moved=app::RainmeterEntries(L"bbbbbbbbbbbbbbbb");
            CHECK(moved.size()==1);
            if (!moved.empty()) {
                moved[0].x=17;moved[0].size=35;moved[0].visible=false;
                CHECK(app::PlaceRainmeterEntry(moved[0]));
                const auto placed=app::RainmeterEntries(L"bbbbbbbbbbbbbbbb");
                CHECK(placed.size()==1 && placed[0].x==17 && placed[0].size==35 && !placed[0].visible);
                app::RemoveRainmeterEntries(L"bbbbbbbbbbbbbbbb");
                CHECK(!fs::exists(first[0].root));
            }
        }
    }
    animelogon::paths::UseSandbox(previous);
    animelogon::secure::RemoveTree(root.wstring());
}
