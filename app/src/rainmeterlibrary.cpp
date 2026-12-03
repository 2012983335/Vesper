#include "rainmeterlibrary.h"
#include "rainmetersession.h"
#include "rainmeterroles.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include "animelogon/theme.h"
#include "animelogon/secure.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <algorithm>
#include <sstream>
namespace app {
namespace {
namespace fs = std::filesystem;
std::wstring Store() { return animelogon::paths::UserDataDir() + L"\\rainmeter-components"; }
bool ValidId(const std::wstring &id) {
    return id.size() == 16 && id.find_first_not_of(L"0123456789abcdef") == std::wstring::npos;
}
std::wstring Field(const std::wstring &manifest, const wchar_t *key) {
    wchar_t value[32768]{};
    GetPrivateProfileStringW(L"Component", key, L"", value, 32768, manifest.c_str());
    return value;
}
bool WriteEntry(const RainmeterEntry &entry) {
    if (!ValidId(entry.id) || !ValidId(entry.package) || !animelogon::IsThemeId(entry.theme) ||
        !std::isfinite(entry.x) || !std::isfinite(entry.y) || !std::isfinite(entry.size) ||
        !std::isfinite(entry.layoutX) || !std::isfinite(entry.layoutY) ||
        !std::isfinite(entry.canvasWidth) || !std::isfinite(entry.canvasHeight) ||
        entry.layoutX<0 || entry.layoutY<0 || entry.canvasWidth<0 || entry.canvasHeight<0 ||
        entry.canvasWidth>32768 || entry.canvasHeight>32768 || entry.layoutX>32768 || entry.layoutY>32768 ||
        entry.x<0 || entry.x>100 || entry.y<0 || entry.y>100 || entry.size<1 || entry.size>100) return false;
    const auto relative=fs::path(entry.file).lexically_relative(entry.root);
    if (relative.empty() || relative.is_absolute() || *relative.begin()==L"..") return false;
    std::wstring name=entry.name.substr(0,128);
    for (auto &letter : name) if (letter<32) letter=L' ';
    const auto text=L"[Component]\r\nVersion=1\r\nTheme="+entry.theme+L"\r\nName="+name+
        L"\r\nPackage="+entry.package+L"\r\nFile="+relative.wstring()+L"\r\nX="+std::to_wstring(entry.x)+L"\r\nY="+std::to_wstring(entry.y)+
        L"\r\nLayoutX="+std::to_wstring(entry.layoutX)+L"\r\nLayoutY="+std::to_wstring(entry.layoutY)+
        L"\r\nCanvasWidth="+std::to_wstring(entry.canvasWidth)+L"\r\nCanvasHeight="+std::to_wstring(entry.canvasHeight)+
        L"\r\nSize="+std::to_wstring(entry.size)+L"\r\nVisible="+(entry.visible?L"1":L"0")+
        L"\r\nTrusted="+(entry.trusted?L"1":L"0")+L"\r\n";
    const auto directory=fs::path(Store())/entry.id;
    const auto temporary=directory/L"component.pending";
    std::ofstream output(temporary,std::ios::binary);
    const wchar_t bom=0xfeff;
    output.write(reinterpret_cast<const char*>(&bom),sizeof(bom));
    output.write(reinterpret_cast<const char*>(text.data()),text.size()*sizeof(wchar_t));
    if (!output) return false;
    output.close();
    return MoveFileExW(temporary.c_str(),(directory/L"component.ini").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
}
fs::path SuiteDirectory(const RainmeterEntry &entry) {
    const auto relative=fs::path(entry.file).lexically_relative(entry.root);
    fs::path directory=entry.root;bool skins=false;
    for(const auto &part:relative) {
        directory/=part;
        if(skins)return part==L"Refract"||part==L"VisBubble"||part==L"Zappo"?directory:fs::path{};
        skins=_wcsicmp(part.c_str(),L"Skins")==0;
    }
    return {};
}
std::wstring Suite(const RainmeterEntry &entry) {return SuiteDirectory(entry).filename().wstring();}
fs::path VariablesFile(const RainmeterEntry &entry) {
    const auto suite=Suite(entry);
    if (suite.empty()) return {};
    return SuiteDirectory(entry)/(suite==L"Refract"?L"@Resources/settings.inc":suite==L"Zappo"?L"@Resources/Variables.inc":L"Settings.inc");
}
fs::path PreferencesFile(const RainmeterEntry &entry) {
    const auto suite=Suite(entry);
    if (suite.empty() || !animelogon::IsThemeId(entry.theme)) return {};
    return fs::path(Store())/L"settings"/entry.theme/(suite+L".ini");
}
std::wstring Variable(const fs::path &file,const std::wstring &key) {
    wchar_t buffer[4096]{};
    GetPrivateProfileStringW(L"Variables",key.c_str(),L"",buffer,4096,file.c_str());
    return buffer;
}
bool ValidColor(const std::wstring &value) {
    if ((value.size()==6 || value.size()==8) && value.find_first_not_of(L"0123456789abcdefABCDEF")==std::wstring::npos) return true;
    std::wistringstream input(value);std::wstring channel;int count=0;
    while (std::getline(input,channel,L',')) {
        if (channel.empty() || channel.find_first_not_of(L"0123456789")!=std::wstring::npos || channel.size()>3 || std::stoi(channel)>255) return false;
        ++count;
    }
    return (count==3 || count==4) && !value.empty() && value.back()!=L',';
}
bool ValidGradient(const std::wstring &value) {
    std::wistringstream input(value);std::wstring stop;double previous=-1;unsigned count=0;
    while (std::getline(input,stop,L'|')) {
        if (++count>32) return false;
        const auto colon=stop.find(L':');
        if (!ValidColor(stop.substr(0,colon))) return false;
        if (colon!=stop.npos) {
            const auto position=stop.substr(colon+1);wchar_t *end=nullptr;
            const auto number=wcstod(position.c_str(),&end);
            if (position.empty() || !end || *end || !std::isfinite(number) || number<0 || number>100 || number<=previous) return false;
            previous=number;
        }
    }
    return count>0 && value.back()!=L'|';
}
bool CopyPreferences(const std::wstring &from,const std::wstring &to) {
    const auto base=fs::path(Store())/L"settings";
    const auto source=base/from,target=base/to;
    const auto staged=base/(to+L"-"+animelogon::RandomHex(8));
    const auto backup=base/(to+L"-"+animelogon::RandomHex(8));
    std::error_code error;
    fs::create_directories(staged,error);
    if (error) return false;
    if (fs::exists(source,error)) fs::copy(source,staged,fs::copy_options::recursive|fs::copy_options::overwrite_existing,error);
    if (error) {animelogon::secure::RemoveTree(staged.wstring());return false;}
    const bool existed=fs::exists(target,error);
    if (error || (existed && !MoveFileExW(target.c_str(),backup.c_str(),MOVEFILE_WRITE_THROUGH))) {
        animelogon::secure::RemoveTree(staged.wstring());return false;
    }
    if (!MoveFileExW(staged.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) {
        if (existed) MoveFileExW(backup.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH);
        animelogon::secure::RemoveTree(staged.wstring());return false;
    }
    if (existed) animelogon::secure::RemoveTree(backup.wstring());
    return true;
}
bool Referenced(const std::wstring &package) {
    std::error_code error;
    for (fs::directory_iterator it(Store(),error),end;!error && it!=end;it.increment(error)) {
        const auto id=it->path().filename().wstring();
        if (!ValidId(id)) continue;
        const auto manifest=(it->path()/L"component.ini").wstring();
        if (Field(manifest,L"Version")!=L"1") continue;
        auto source=Field(manifest,L"Package");
        if (source.empty()) source=id;
        if (source==package) return true;
    }
    return error?true:false; // Do not remove resources when their references cannot be read.
}
}
std::vector<RainmeterEntry> RainmeterEntries(const std::wstring &theme) {
    std::vector<RainmeterEntry> result;
    if (!animelogon::IsThemeId(theme)) return result;
    std::error_code error;
    for (fs::directory_iterator it(Store(),error),end;!error && it!=end;it.increment(error)) {
        const auto &directory=*it;
        const auto id = directory.path().filename().wstring();
        if (!ValidId(id) || !directory.is_directory(error) || (GetFileAttributesW(directory.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        const auto manifest = (directory.path()/L"component.ini").wstring();
        if (Field(manifest,L"Version") != L"1" || Field(manifest,L"Theme") != theme) continue;
        const auto relative = fs::path(Field(manifest,L"File"));
        if (relative.empty() || relative.is_absolute() || *relative.begin() == L"..") continue;
        auto source=Field(manifest,L"Package");
        if (source.empty()) source=id;
        if (!ValidId(source)) continue;
        const auto root = fs::path(Store())/source/L"session"/L"package";
        const auto file = (root/relative).lexically_normal();
        const auto check = file.lexically_relative(root);
        if (check.empty() || *check.begin() == L".." || !fs::is_regular_file(file,error)) continue;
        const auto name = Field(manifest,L"Name");
        if (!name.empty()) {
            RainmeterEntry entry{id,name,theme,file.wstring(),root.wstring()};
            entry.package=source;
            const auto number=[&](const wchar_t *key,double fallback,double min,double max) {
                const auto value=Field(manifest,key);
                if (value.empty()) return fallback;
                wchar_t *end=nullptr;
                const double parsed=wcstod(value.c_str(),&end);
                return end && !*end && std::isfinite(parsed) && parsed>=min && parsed<=max ? parsed : fallback;
            };
            entry.x=number(L"X",50,0,100);entry.y=number(L"Y",50,0,100);entry.size=number(L"Size",20,1,100);
            entry.layoutX=number(L"LayoutX",0,0,32768);entry.layoutY=number(L"LayoutY",0,0,32768);
            entry.canvasWidth=number(L"CanvasWidth",0,0,32768);entry.canvasHeight=number(L"CanvasHeight",0,0,32768);
            entry.trusted=Field(manifest,L"Trusted")==L"1";
            entry.visible=entry.trusted && Field(manifest,L"Visible")!=L"0";
            for (const auto &property : RainmeterProperties(entry)) entry.variables[property.key]=property.value;
            result.push_back(std::move(entry));
        }
        if (result.size() >= 128) break;
    }
    return result;
}
bool SaveRainmeterEntry(const std::wstring &engine, const std::wstring &file, const std::wstring &root,
                        const std::wstring &name, const std::wstring &theme, std::wstring *id, std::wstring *error, const std::function<bool()> &keepGoing) {
    if (!animelogon::IsThemeId(theme)) { if(error)*error=L"Invalid theme"; return false; }
    const auto selectedSource=fs::path(file).lexically_relative(fs::path(root));
    if (rainmeter::IsAuxiliaryConfig(selectedSource.wstring())) {
        if(error)*error=L"This configuration is a settings or helper window, not a lock-screen widget.";
        return false;
    }
    const auto componentId = animelogon::RandomHex(8);
    const fs::path directory = fs::path(Store())/componentId;
    bool created = false;
    try {
        fs::create_directories(Store());
        created = fs::create_directory(directory);
        if (!created) throw std::runtime_error("Component directory already exists");
        rainmeter::PreparedSkin prepared;
        if (!rainmeter::PrepareSkin(engine,file,root,(directory/L"session").wstring(),&prepared,error,keepGoing)) {
            animelogon::secure::RemoveTree(directory.wstring()); return false;
        }
        const auto &relative = prepared.source;
        // The saved package remains original. Each running preview gets its own bridge settings.
        fs::copy_file(file,directory/L"session"/L"package"/relative,fs::copy_options::overwrite_existing);
        std::wstring label = name.substr(0,128);
        for (auto &letter : label) if (letter < 32) letter = L' ';
        const auto text = L"[Component]\r\nVersion=1\r\nTrusted=1\r\nTheme=" + theme + L"\r\nName=" + label + L"\r\nFile=" + relative + L"\r\n";
        if (keepGoing && !keepGoing()) throw std::runtime_error("Operation cancelled");
        const auto temporary = directory/L"component.pending";
        std::ofstream output(temporary,std::ios::binary);
        const wchar_t bom=0xfeff;
        output.write(reinterpret_cast<const char*>(&bom),sizeof(bom));
        output.write(reinterpret_cast<const char*>(text.data()),text.size()*sizeof(wchar_t));
        if (!output) throw std::runtime_error("Cannot save component metadata");
        output.close();
        if (!MoveFileExW(temporary.c_str(),(directory/L"component.ini").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot commit component metadata");
        *id=componentId;
        return true;
    } catch (const std::exception &failure) {
        if (created) animelogon::secure::RemoveTree(directory.wstring());
        if (error) { const std::string message=failure.what();error->assign(message.begin(),message.end()); }
        return false;
    }
}
std::vector<RainmeterProperty> RainmeterProperties(const RainmeterEntry &entry) {
    const auto source=VariablesFile(entry),preferences=PreferencesFile(entry);
    if (source.empty() || !fs::is_regular_file(source)) return {};
    std::vector<RainmeterProperty> properties;
    const auto add=[&](const std::wstring &key,const std::wstring &type,const std::wstring &choices=L"",double min=0,double max=0,double step=1) {
        auto value=Variable(preferences,key);
        if (value.empty()) value=Variable(source,key);
        properties.push_back({key,value,type,choices,min,max,step});
    };
    if (Suite(entry)==L"Refract") {
        add(L"Theme",L"select",L"0|1|2|3|4|5|6|7");
        const auto theme=properties.front().value;
        if (theme.size()==1 && theme[0]>=L'0' && theme[0]<=L'7')
            for (const auto *color : {L"AccentColor",L"HighlightTextColor",L"GraphColor",L"NormalTextColor"}) add(color+theme,L"color");
    } else if(Suite(entry)==L"Zappo") {
        add(L"Latitude",L"number",L"",-90,90,0.000001);
        add(L"Longitude",L"number",L"",-180,180,0.000001);
        add(L"APIKey",L"secret");
    } else {
        add(L"FFTSize",L"select",L"256|512|1024|2048|3072|4096");
        const bool stereo=fs::path(entry.file).filename()==L"WaveStereo.ini";
        add(L"ItemColor",stereo?L"color":L"gradient");add(L"ItemColor2",stereo?L"color":L"gradient");
        add(L"Radius",L"number",L"",0,1024,4);add(L"RadiusY",L"number",L"",0,1024,4);
        add(L"ItemWidth",L"number",L"",1,128);add(L"NumOfItems",L"number",L"",5,128);
        add(L"FFTAttack",L"number",L"",0,1000);add(L"FFTDecay",L"number",L"",0,1000);
        add(L"FreqMin",L"number",L"",0,320,10);add(L"FreqMax",L"number",L"",0,24000,10);
        add(L"Sensitivity",L"number",L"",0,100);
        add(L"ExtrudeMax",L"number",L"",4,512,4);add(L"ExtrudeMin",L"number",L"",0,32);
        add(L"AngleStartDeg",L"number",L"",0,360);add(L"AngleTotalDeg",L"number",L"",0,360);
        add(L"Smoothing",L"number",L"",0,1,0.1);
        add(L"Inward",L"select",L"0|1");add(L"ClockWise",L"select",L"0|1");
        add(L"AudioDevicePort",L"select",L"Input|Output");
    }
    return properties;
}
bool SetRainmeterProperty(const RainmeterEntry &entry,const std::wstring &key,const std::wstring &value) {
    const auto properties=RainmeterProperties(entry);
    const auto found=std::find_if(properties.begin(),properties.end(),[&](const auto &property){return property.key==key;});
    if (found==properties.end() || value.empty() || value.size()>4096) return false;
    if (found->type==L"select") {
        if (value.find(L'|')!=value.npos || (L"|"+found->choices+L"|").find(L"|"+value+L"|")==std::wstring::npos) return false;
    } else if (found->type==L"number") {
        wchar_t *end=nullptr;const auto number=wcstod(value.c_str(),&end);
        if (!end || *end || !std::isfinite(number) || number<found->min || number>found->max) return false;
    } else if (found->type==L"secret") {
        if(value.size()!=32 || value.find_first_not_of(L"0123456789abcdefABCDEF")!=value.npos)return false;
    } else if (found->type==L"gradient") {
        if (!ValidGradient(value)) return false;
    } else if (!ValidColor(value)) return false;
    const auto file=PreferencesFile(entry);
    std::error_code error;fs::create_directories(file.parent_path(),error);
    if (error) return false;
    const auto temporary=file.wstring()+L"."+animelogon::RandomHex(8)+L".pending";
    if (fs::exists(file)) {
        if (!CopyFileW(file.c_str(),temporary.c_str(),TRUE)) return false;
    } else {
        std::ofstream output(temporary,std::ios::binary);const wchar_t bom=0xfeff;
        output.write(reinterpret_cast<const char*>(&bom),2);
        if (!output) return false;
    }
    const bool saved=WritePrivateProfileStringW(L"Variables",key.c_str(),value.c_str(),temporary.c_str()) &&
        MoveFileExW(temporary.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    if (!saved) DeleteFileW(temporary.c_str());
    return saved;
}
bool ApplyRainmeterProperties(const RainmeterEntry &entry,const std::wstring &workingDirectory) {
    if (entry.variables.empty()) return true;
    const auto relative=VariablesFile(entry).lexically_relative(SuiteDirectory(entry).parent_path().parent_path());
    if (relative.empty() || relative.is_absolute() || *relative.begin()==L"..") return false;
    const auto file=fs::path(workingDirectory)/L"package"/relative;
    for (const auto &[key,value] : entry.variables)
        if (!WritePrivateProfileStringW(L"Variables",key.c_str(),value.c_str(),file.c_str())) return false;
    return true;
}
bool PlaceRainmeterEntry(const RainmeterEntry &entry) {
    if (!ValidId(entry.id)) return false;
    const fs::path directory=fs::path(Store())/entry.id;
    const auto manifest=(directory/L"component.ini").wstring();
    if (Field(manifest,L"Theme")!=entry.theme) return false;
    return WriteEntry(entry);
}
bool RemoveRainmeterEntry(const std::wstring &id) {
    if (!ValidId(id)) return false;
    const auto directory=fs::path(Store())/id;
    const auto manifest=(directory/L"component.ini").wstring();
    auto source=Field(manifest,L"Package");
    if (source.empty()) source=id;
    if (!ValidId(source) || !DeleteFileW(manifest.c_str())) return false;
    bool ok=true;
    if (id!=source || !Referenced(source)) ok=animelogon::secure::RemoveTree(directory.wstring())==ERROR_SUCCESS;
    if (source!=id && !Referenced(source)) ok=(animelogon::secure::RemoveTree((fs::path(Store())/source).wstring())==ERROR_SUCCESS)&&ok;
    return ok;
}
void RemoveRainmeterEntries(const std::wstring &theme) {
    for (const auto &entry : RainmeterEntries(theme)) RemoveRainmeterEntry(entry.id);
}
bool CopyRainmeterEntries(const std::wstring &from,const std::wstring &to) {
    if (from==to || !animelogon::IsThemeId(to)) return false;
    const auto previous=RainmeterEntries(to);
    std::vector<std::wstring> created;
    for (auto entry : RainmeterEntries(from)) {
        entry.id=animelogon::RandomHex(8); entry.theme=to;
        std::error_code error;
        if (!fs::create_directory(fs::path(Store())/entry.id,error)) {
            for (const auto &id : created) RemoveRainmeterEntry(id);
            return false;
        }
        if (!WriteEntry(entry)) {
            animelogon::secure::RemoveTree((fs::path(Store())/entry.id).wstring());
            for (const auto &id : created) RemoveRainmeterEntry(id);
            return false;
        }
        created.push_back(entry.id);
    }
    if (!CopyPreferences(from,to)) {
        for (const auto &id : created) RemoveRainmeterEntry(id);
        return false;
    }
    bool ok=true;
    for (const auto &entry : previous) ok=RemoveRainmeterEntry(entry.id)&&ok;
    return ok;
}
bool MoveRainmeterEntries(const std::wstring &from,const std::wstring &to) {
    if (from==to || !animelogon::IsThemeId(to)) return false;
    auto entries=RainmeterEntries(from);
    for (size_t i=0;i<entries.size();++i) {
        entries[i].theme=to;
        if (WriteEntry(entries[i])) continue;
        for (size_t done=0;done<i;++done) { entries[done].theme=from;WriteEntry(entries[done]); }
        return false;
    }
    if (!CopyPreferences(from,to)) {
        for (auto &entry : entries) {entry.theme=from;WriteEntry(entry);}
        return false;
    }
    animelogon::secure::RemoveTree((fs::path(Store())/L"settings"/from).wstring());
    return true;
}
}
