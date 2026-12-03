#include "rainmeterlibrary.h"
#include "animelogon/paths.h"
#include <iostream>
int wmain(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    animelogon::paths::UseSandbox(argv[1]);
    const std::wstring operation = argv[2];
    if ((operation == L"save" || operation == L"cancel") && argc == 7) {
        std::wstring id,error;
        const bool cancel = operation == L"cancel";
        const auto engine = animelogon::paths::ModuleDir()+L"runtime\\rainmeter";
        const bool saved = app::SaveRainmeterEntry(engine,argv[3],argv[4],argv[6],argv[5],&id,&error,[cancel]{return !cancel;});
        if (cancel) return saved || !app::RainmeterEntries(argv[5]).empty() ? 3 : 0;
        if (!saved) { std::wcerr << error << L'\n';return 1; }
        std::wcout << id << L'\n'; return 0;
    }
    if (operation == L"place-layout" && argc == 4) {
        auto entries=app::RainmeterEntries(argv[3]);
        if (entries.size()!=1) return 3;
        auto &entry=entries.front();
        entry.layoutX=1520;entry.layoutY=593;entry.canvasWidth=1920;entry.canvasHeight=1080;
        if (!app::PlaceRainmeterEntry(entry)) return 4;
        const auto restored=app::RainmeterEntries(argv[3]);
        return restored.size()==1 && restored[0].layoutX==1520 && restored[0].layoutY==593 &&
            restored[0].canvasWidth==1920 && restored[0].canvasHeight==1080 ? 0 : 5;
    }
    if (operation == L"verify-layout" && argc == 4) {
        const auto entries=app::RainmeterEntries(argv[3]);
        return entries.size()==1 && entries[0].layoutX==1520 && entries[0].layoutY==593 &&
            entries[0].canvasWidth==1920 && entries[0].canvasHeight==1080 ? 0 : 5;
    }
    if (operation == L"property" && argc == 6) {
        const auto entries=app::RainmeterEntries(argv[3]);
        return entries.empty() || !app::SetRainmeterProperty(entries.front(),argv[4],argv[5]) ? 1 : 0;
    }
    if (operation == L"properties" && argc == 4) {
        const auto entries=app::RainmeterEntries(argv[3]);
        if (entries.empty()) return 3;
        for (const auto &property : app::RainmeterProperties(entries.front())) std::wcout<<property.key<<L"="<<property.value<<L'\n';
        return 0;
    }
    if (operation == L"apply" && argc == 5) {
        const auto entries=app::RainmeterEntries(argv[3]);
        return entries.empty() || !app::ApplyRainmeterProperties(entries.front(),argv[4]) ? 1 : 0;
    }
    if (operation == L"list" && argc == 4) {
        for (const auto &entry : app::RainmeterEntries(argv[3])) std::wcout << entry.id << L'\n';
        return 0;
    }
    if (operation == L"remove" && argc == 4) return app::RemoveRainmeterEntry(argv[3]) ? 0 : 1;
    if (operation == L"copy" && argc == 5) return app::CopyRainmeterEntries(argv[3],argv[4]) ? 0 : 1;
    if (operation == L"move" && argc == 5) return app::MoveRainmeterEntries(argv[3],argv[4]) ? 0 : 1;
    if (operation == L"remove-theme" && argc == 4) { app::RemoveRainmeterEntries(argv[3]);return 0; }
    return 2;
}
