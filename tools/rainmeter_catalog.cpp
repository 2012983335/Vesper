#include "rainmeter.h"
#include <iostream>
#include "json.h"
#include "animelogon/text.h"
int wmain(int argc, wchar_t **argv) try {
    if (argc != 3 && argc != 4) return 2;
    const auto result = rainmeter::Read(argv[1], argv[2], {}, true);
    if (!result.error.empty()) { std::wcerr << result.error << L'\n'; return 1; }
    if (argc==4 && std::wstring(argv[3])==L"--json") {
        json::Writer output;output.BeginArray();
        for (size_t i=0;i<result.originals.size();++i) {
            const auto &skin=result.originals[i];
            output.BeginObject().Member(L"index",(int)i).Member(L"name",skin.name).Member(L"source",skin.source).Member(L"root",skin.root).Member(L"file",skin.file).Member(L"information",skin.information)
                .Member(L"layoutActive",skin.layoutActive).Member(L"layoutX",skin.layoutX).Member(L"layoutY",skin.layoutY).Member(L"kind",skin.kind).Member(L"auxiliary",skin.auxiliary).Member(L"token",animelogon::RandomHex(8)).EndObject();
        }
        output.EndArray();std::cout<<animelogon::ToUtf8(output.text())<<'\n';
        return result.originals.empty()?3:0;
    }
    std::wcout << result.originals.size() << L" original skins\n";
    for (const auto &skin : result.originals) std::wcout << skin.source << L'\n';
    return result.originals.empty() ? 3 : 0;
} catch(const std::exception &failure) {
    std::cerr<<failure.what()<<'\n';return 1;
}
