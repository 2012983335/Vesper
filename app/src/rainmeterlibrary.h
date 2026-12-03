#pragma once
#include <string>
#include <functional>
#include <vector>
#include <map>
namespace app {
struct RainmeterEntry {
    std::wstring id, name, theme, file, root;
    double x=50, y=50, size=20;
    double layoutX=0, layoutY=0, canvasWidth=0, canvasHeight=0;
    bool visible=true;
    std::map<std::wstring,std::wstring> variables;
    std::wstring package; // shared immutable source; bindings may be copied without duplicating the suite
    bool trusted=false;
};
std::vector<RainmeterEntry> RainmeterEntries(const std::wstring &theme);
bool SaveRainmeterEntry(const std::wstring &engine, const std::wstring &file, const std::wstring &root,
                        const std::wstring &name, const std::wstring &theme, std::wstring *id, std::wstring *error, const std::function<bool()> &keepGoing = {});
struct RainmeterProperty {
    std::wstring key, value, type, choices;
    double min=0,max=0,step=1;
};
std::vector<RainmeterProperty> RainmeterProperties(const RainmeterEntry &entry);
bool SetRainmeterProperty(const RainmeterEntry &entry,const std::wstring &key,const std::wstring &value);
bool ApplyRainmeterProperties(const RainmeterEntry &entry,const std::wstring &workingDirectory);
bool PlaceRainmeterEntry(const RainmeterEntry &entry);
bool RemoveRainmeterEntry(const std::wstring &id);
bool CopyRainmeterEntries(const std::wstring &from, const std::wstring &to);
bool MoveRainmeterEntries(const std::wstring &from, const std::wstring &to);
void RemoveRainmeterEntries(const std::wstring &theme);
}
