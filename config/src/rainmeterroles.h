#pragma once
#include <string>
#include <cwctype>
namespace rainmeter {
// Known settings/pop-up configs and desktop-only helpers are not lock-screen widgets.
inline bool IsAuxiliaryConfig(const std::wstring &source) {
    std::wstring name;
    for (size_t i=0;i<=source.size();++i) {
        const wchar_t c=i<source.size()?source[i]:L'/';
        if (c==L'/'||c==L'\\') {
            if (name.size()>4 && name.substr(name.size()-4)==L".ini") name.resize(name.size()-4);
            if (name==L"theme"||name==L"settings"||name==L"settingswindow"||name==L"colorpopup"||name==L"gradientwindow"||
                name==L"selectpopup"||name==L"translucenttaskbar") return true;
            name.clear();
        } else if (!iswspace(c)&&c!=L'_'&&c!=L'-') name+=wchar_t(towlower(c));
    }
    return false;
}
}
