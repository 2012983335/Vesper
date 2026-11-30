#pragma once
#include <string>
#include <vector>
#include <functional>
namespace rainmeter {
struct Component {
    std::wstring name, author, source, note;
    std::string xml;
};
struct Scan {
    std::vector<Component> components;
    std::vector<std::wstring> rejected;
    std::wstring error;
};
// Converts clock text and static decorations. Scripts and plugins are never executed.
bool ConvertText(const std::wstring &ini, const std::wstring &name, Component *out, std::wstring *why);
Scan Read(const std::wstring &source, const std::wstring &scratch, const std::function<bool()> &keepGoing = {});
}
