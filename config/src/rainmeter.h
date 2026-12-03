#pragma once
#include <string>
#include <vector>
#include <functional>
#include "rainmeterroles.h"
namespace rainmeter {
struct Component {
    std::wstring name, author, source, note;
    std::string xml;
};
struct OriginalSkin {
    std::wstring name, source, file, root;
    std::wstring kind;
    bool auxiliary=false;
    bool layoutActive=false;
    double layoutX=0, layoutY=0;
    std::wstring information;
};
struct Scan {
    std::vector<OriginalSkin> originals;
    std::vector<Component> components;
    std::vector<std::wstring> rejected;
    std::vector<std::wstring> layoutWarnings;
    std::wstring error;
};
// Converts clock text and static decorations. Scripts and plugins are never executed.
bool ConvertText(const std::wstring &ini, const std::wstring &name, Component *out, std::wstring *why);
Scan Read(const std::wstring &source, const std::wstring &scratch, const std::function<bool()> &keepGoing = {}, bool preserveRuntime = false);
}
