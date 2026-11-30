#include "rainmeter.h"
#include "animelogon/clock.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/skin.h"
#include "animelogon/text.h"
#include "animelogon/xml.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
using namespace animelogon;
namespace rainmeter {
namespace {
using Values=std::map<std::wstring,std::wstring>;
struct Section { std::wstring name; Values values; };
std::wstring Lower(std::wstring s){for(auto &c:s)c=(wchar_t)towlower(c);return s;}
std::wstring Trim(std::wstring s){auto a=s.find_first_not_of(L" \t\r\n"),b=s.find_last_not_of(L" \t\r\n");return a==s.npos?L"":s.substr(a,b-a+1);}
std::wstring Get(const Values &v,const wchar_t *key,const wchar_t *fallback=L""){auto it=v.find(key);return it==v.end()?fallback:it->second;}
std::vector<Section> Parse(const std::wstring &text){
    std::vector<Section> sections;std::wistringstream in(text);std::wstring line;
    while(std::getline(in,line)){line=Trim(line);if(line.empty()||line[0]==L';'||line[0]==0xFEFF)continue;
        if(line.front()==L'['&&line.back()==L']'){const auto name=Lower(Trim(line.substr(1,line.size()-2)));auto it=std::find_if(sections.begin(),sections.end(),[&](const auto &s){return s.name==name;});if(it==sections.end())sections.push_back({name,{}});else {auto copy=*it;sections.erase(it);sections.push_back(std::move(copy));}continue;}
        auto eq=line.find(L'=');if(eq!=line.npos&&!sections.empty())sections.back().values[Lower(Trim(line.substr(0,eq)))]=Trim(line.substr(eq+1));
    }return sections;
}
std::wstring Expand(std::wstring text,const Values &vars){
    for(int pass=0;pass<12;++pass){bool changed=false;size_t at=0;
        while((at=text.find(L'#',at))!=text.npos){const auto end=text.find(L'#',at+1);if(end==text.npos)break;auto it=vars.find(Lower(text.substr(at+1,end-at-1)));if(it==vars.end()){at=end+1;continue;}text.replace(at,end-at+1,it->second);at+=it->second.size();changed=true;if(text.size()>4096)return L"";}
        if(!changed)break;
    }return text;
}
// Arithmetic used for dimensions and positions; no functions, scripts or commands.
struct Number {
    const wchar_t *p;bool ok=true;
    void Space(){while(iswspace(*p))++p;}
    double Atom(){Space();if(*p==L'('){++p;double n=Expr();Space();if(*p!=L')')ok=false;else ++p;return n;}wchar_t *end=nullptr;double n=wcstod(p,&end);if(end==p){ok=false;return 0;}p=end;return n;}
    double Term(){double n=Atom();for(;;){Space();const wchar_t op=*p;if(op!=L'*'&&op!=L'/')return n;++p;const double b=Atom();if(op==L'/'&&b==0){ok=false;return 0;}n=op==L'*'?n*b:n/b;}}
    double Expr(){double n=Term();for(;;){Space();const wchar_t op=*p;if(op!=L'+'&&op!=L'-')return n;++p;const double b=Term();n=op==L'+'?n+b:n-b;}}
};
bool Numeric(const std::wstring &s,double *out){if(s.size()>256)return false;Number n{s.c_str()};const double v=n.Expr();n.Space();if(!n.ok||*n.p||!std::isfinite(v)||std::abs(v)>100000)return false;*out=v;return true;}
bool Color(std::wstring value,std::wstring *out){
    if(value.empty())value=L"255,255,255,255";
    if(value[0]==L'#'&&(value.size()==7||value.size()==9)){*out=value;return true;}
    std::replace(value.begin(),value.end(),L',',L' ');std::wistringstream in(value);int r=0,g=0,b=0,a=255;if(!(in>>r>>g>>b))return false;in>>a;
    if(r<0||r>255||g<0||g>255||b<0||b>255||a<0||a>255)return false;*out=Format(L"#%02X%02X%02X%02X",r,g,b,a);return true;
}
bool TimeFormat(const std::wstring &value,std::wstring *out){
    static const std::map<wchar_t,const wchar_t*> tokens{{L'H',L"{time.hour}"},{L'I',L"{time.hour}"},{L'M',L"{time.minute}"},{L'S',L"{time.second}"},{L'p',L"{ampm}"},{L'A',L"{weekday}"},{L'a',L"{weekday.short}"},{L'B',L"{month}"},{L'b',L"{month.short}"},{L'm',L"{month.number}"},{L'd',L"{day.padded}"},{L'Y',L"{year}"},{L'y',L"{year.short}"}};
    out->clear();for(size_t n=0;n<value.size();++n){if(value[n]!=L'%'){*out+=value[n];continue;}if(++n>=value.size())return false;bool unpadded=value[n]==L'#';if(unpadded&&++n>=value.size())return false;if(value[n]==L'%'){*out+=L'%';continue;}auto it=tokens.find(value[n]);if(it==tokens.end())return false;*out+=unpadded&&value[n]==L'd'?L"{day}":it->second;}return true;
}
bool Decode(const std::wstring &path,std::wstring *text){
    std::vector<uint8_t> bytes;if(!secure::ReadFileBytes(path,&bytes,512*1024))return false;
    if(bytes.size()>=2&&bytes[0]==0xFF&&bytes[1]==0xFE){if(bytes.size()%2)return false;text->assign((const wchar_t*)(bytes.data()+2),(bytes.size()-2)/2);return true;}
    size_t skip=bytes.size()>=3&&bytes[0]==0xEF&&bytes[1]==0xBB&&bytes[2]==0xBF?3:0;
    const char *source=(const char*)bytes.data()+skip;const int count=(int)(bytes.size()-skip);
    UINT page=CP_UTF8;int size=MultiByteToWideChar(page,MB_ERR_INVALID_CHARS,source,count,nullptr,0);
    if(!size){page=CP_ACP;size=MultiByteToWideChar(page,0,source,count,nullptr,0);}if(!size)return false;
    text->resize(size);MultiByteToWideChar(page,0,source,count,text->data(),size);return true;
}
std::wstring Full(const std::wstring &path){wchar_t full[32768]{};return GetFullPathNameW(path.c_str(),(DWORD)std::size(full),full,nullptr)?full:L"";}
bool Includes(const std::wstring &path,const std::wstring &root,Values &vars,std::set<std::wstring> &seen,std::wstring *out,int depth=0){
    const auto full=Full(path),base=Lower(Full(root)+L"\\");
    if(depth>12||seen.size()>128||Lower(full).rfind(base,0)!=0||!seen.insert(Lower(full)).second)return false;
    std::wstring text;if(!Decode(full,&text))return false;std::wistringstream in(text);std::wstring line,section;
    while(std::getline(in,line)){const auto clean=Trim(line);if(clean.size()>2&&clean.front()==L'['&&clean.back()==L']')section=Lower(clean.substr(1,clean.size()-2));
        auto eq=clean.find(L'=');if(eq!=clean.npos){const auto key=Lower(Trim(clean.substr(0,eq))),value=Trim(clean.substr(eq+1));
            if(section==L"variables")vars[key]=value;
            if(key.rfind(L"@include",0)==0){auto name=Expand(value,vars);if(name.size()>1&&name.front()==L'"'&&name.back()==L'"')name=name.substr(1,name.size()-2);
                const auto target=std::filesystem::path(name).is_absolute()?name:(std::filesystem::path(full).parent_path()/name).wstring();
                if(!Includes(target,root,vars,seen,out,depth+1))return false;*out+=L"\n["+section+L"]\n";continue;}
        }*out+=line+L"\n";if(out->size()>1024*1024)return false;
    }seen.erase(Lower(full));return true;
}
}
bool ConvertText(const std::wstring &ini,const std::wstring &name,Component *out,std::wstring *why){
    auto sections=Parse(ini);if(sections.size()>512){*why=L"too many sections";return false;}
    std::map<std::wstring,Values> table;for(const auto &s:sections)table[s.name]=s.values;
    const auto vars=table[L"variables"];auto resolve=[&](const std::wstring &v){return Expand(v,vars);};
    struct Meter {std::wstring text,font,color,align,weight,style,casing;double x=0,y=0,width=0,height=0,px=0;};
    std::vector<Meter> meters;int skipped=0;bool clock=false;double previousX=0,previousY=0,previousW=0,previousH=0;
    for(const auto &section:sections){auto values=section.values;if(!values.count(L"meter"))continue;
        if(Lower(resolve(Get(values,L"hidden",L"0")))==L"1")continue;
        if(Lower(Get(values,L"meter"))!=L"string"){++skipped;continue;}
        Values merged;std::wistringstream styles(Get(values,L"meterstyle"));std::wstring style;
        while(std::getline(styles,style,L'|'))for(const auto &[k,v]:table[Lower(Trim(style))])merged[k]=v;
        for(const auto &[k,v]:values)merged[k]=v;for(auto &[k,v]:merged)v=resolve(v);
        Meter m;bool supported=true,usesTime=false;std::wstring text=Get(merged,L"text"),measure=Get(merged,L"measurename");if(text.empty())text=L"%1";
        for(int n=1;n<=8;++n){const auto key=n==1?L"measurename":L"measurename"+std::to_wstring(n);const auto field=Lower(Get(merged,key.c_str()));
            if(field.empty())continue;const auto &source=table[field];std::wstring fill;
            if(Lower(Get(source,L"measure"))!=L"time"||!TimeFormat(resolve(Get(source,L"format",L"%H:%M:%S")),&fill)){supported=false;break;}
            usesTime=true;const auto token=L"%"+std::to_wstring(n);for(size_t at=0;(at=text.find(token,at))!=text.npos;at+=fill.size())text.replace(at,token.size(),fill);
            for(const auto &token2:{L"["+field+L"]",L"["+Get(merged,key.c_str())+L"]"})for(size_t at=0;(at=text.find(token2,at))!=text.npos;at+=fill.size())text.replace(at,token2.size(),fill);
        }
        if(!supported||text.find(L'%')!=text.npos||text.find(L'[')!=text.npos||text.find(L'#')!=text.npos){++skipped;continue;}
        if(!usesTime){if(merged.count(L"leftmouseupaction")||merged.count(L"leftmousedownaction")){++skipped;continue;}}
        m.text=text;m.font=Get(merged,L"fontface",L"Segoe UI");m.align=Lower(Get(merged,L"stringalign",L"left"));if(text.size()>512||m.font.size()>128||(m.align!=L"left"&&m.align!=L"center"&&m.align!=L"right")){++skipped;continue;}
        const auto weight=Lower(Get(merged,L"stringstyle"));m.weight=weight.find(L"bold")!=weight.npos?L"bold":L"regular";m.style=weight.find(L"italic")!=weight.npos?L"italic":L"normal";
        m.casing=Lower(Get(merged,L"stringcase",L"none"));if(m.casing!=L"upper"&&m.casing!=L"lower")m.casing=L"none";
        double points=11;if(!Numeric(Get(merged,L"fontsize",L"11"),&points)||points<1||points>300||!Color(Get(merged,L"fontcolor"),&m.color)){++skipped;continue;}m.px=points*96/72;
        auto coordinate=[&](std::wstring value,double previous,double extent,double *result){bool relative=false,edge=false;if(!value.empty()&&(value.back()==L'r'||value.back()==L'R')){relative=true;edge=value.back()==L'R';value.pop_back();}double n=0;if(!Numeric(value.empty()?L"0":value,&n))return false;*result=n+(relative?previous+(edge?extent:0):0);return true;};
        if(!coordinate(Get(merged,L"x",L"0"),previousX,previousW,&m.x)||!coordinate(Get(merged,L"y",L"0"),previousY,previousH,&m.y)){++skipped;continue;}
        SYSTEMTIME now{};GetLocalTime(&now);const auto sample=FillText(m.text,StandardFormat(L"en-US"),ClockStyle{},now);
        HDC dc=CreateCompatibleDC(nullptr);HFONT font=CreateFontW(-(int)std::lround(m.px),0,0,0,m.weight==L"bold"?FW_BOLD:FW_NORMAL,m.style==L"italic",FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,m.font.c_str());
        auto old=SelectObject(dc,font);SIZE size{};GetTextExtentPoint32W(dc,sample.c_str(),(int)sample.size(),&size);SelectObject(dc,old);DeleteObject(font);DeleteDC(dc);
        m.width=std::max(1.,(double)size.cx);m.height=std::max(m.px,(double)size.cy);previousX=m.x;previousY=m.y;previousW=m.width;previousH=m.height;
        meters.push_back(m);clock=clock||usesTime;
    }
    if(!clock||meters.empty()||meters.size()>skin::kMaxPanels){*why=L"no supported clock/date text, or more than eight text meters";return false;}
    double left=1e9,right=-1e9,top=1e9;for(const auto &m:meters){double x=m.x-(m.align==L"center"?m.width/2:m.align==L"right"?m.width:0);left=std::min(left,x);right=std::max(right,x+m.width);top=std::min(top,m.y);}
    Component converted;converted.name=Get(table[L"metadata"],L"name",name.c_str());converted.author=Get(table[L"metadata"],L"author");const auto license=Get(table[L"metadata"],L"license");if(!license.empty())converted.author+=(converted.author.empty()?L"":L" | ")+license;
    converted.name=converted.name.substr(0,64);converted.author=converted.author.substr(0,128);converted.note=skipped?L"Some non-clock or unsupported meters were omitted.":L"";
    xml::Element root{L"component",{{L"format",L"1"},{L"name",converted.name},{L"author",converted.author}}};
    for(const auto &m:meters){const double base=std::clamp(m.px/10.8,1.,50.);xml::Element panel{L"panel",{{L"anchor",L"top"},{L"align",m.align},{L"size",Format(L"%.4f",base)},{L"margin",L"7"},{L"offset-x",Format(L"%.4f",std::clamp((m.x-(left+right)/2)/19.2,-50.,50.))},{L"offset-y",Format(L"%.4f",std::clamp((m.y-top)/10.8,-50.,50.))}}};
        xml::Element text{L"text",{{L"value",m.text},{L"font",m.font},{L"color",m.color},{L"weight",m.weight},{L"style",m.style},{L"case",m.casing},{L"size",Format(L"%.4f",m.px/(base*10.8))}}};
        xml::Element line{L"line"};line.children.push_back(std::move(text));panel.children.push_back(std::move(line));root.children.push_back(std::move(panel));
    }
    skin::Skin parsed;const auto xml=xml::Write(root);if(!skin::Parse(xml,&parsed,why))return false;converted.xml=skin::Normalize(parsed);*out=std::move(converted);return true;
}
Scan Read(const std::wstring &source,const std::wstring &scratch,const std::function<bool()> &keepGoing){
    Scan result;std::vector<std::filesystem::path> files;const auto extension=Lower(std::filesystem::path(source).extension().wstring());
    std::wstring boundary;
    if(extension==L".ini"){files.push_back(source);boundary=std::filesystem::path(source).parent_path().wstring();
        auto candidate=std::filesystem::path(boundary);for(int n=0;n<8&&!candidate.empty();++n){if(std::filesystem::is_directory(candidate/L"@Resources")){boundary=candidate.wstring();break;}auto parent=candidate.parent_path();if(parent==candidate)break;candidate=parent;}}
    else if(extension==L".rmskin"||extension==L".zip"){
        const auto script=scratch+L"\\unpack.ps1",dest=scratch+L"\\skins";paths::CreateDirectories(dest);
        const std::string code=R"PS(param([string]$Archive,[string]$Destination)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
if((Get-Item -LiteralPath $Archive).Length -gt 134217728){throw 'Archive too large'}
$root=[IO.Path]::GetFullPath($Destination).TrimEnd('\')+'\'
$zip=[IO.Compression.ZipFile]::OpenRead($Archive)
try{$count=0;$total=0
foreach($entry in $zip.Entries){
 if([IO.Path]::GetExtension($entry.FullName) -notin '.ini','.inc'){continue}
 if((++$count) -gt 512 -or $entry.Length -gt 524288){throw 'Too many or too large text files'}
 $target=[IO.Path]::GetFullPath([IO.Path]::Combine($root,$entry.FullName.Replace('/','\')))
 if(!$target.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid archive path'}
 [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))|Out-Null
 $input=$entry.Open();$output=[IO.File]::Open($target,[IO.FileMode]::CreateNew)
 try{$buffer=New-Object byte[] 8192;$written=0
 while(($n=$input.Read($buffer,0,$buffer.Length)) -gt 0){$written+=$n;$total+=$n;if($written -gt 524288 -or $total -gt 16777216){throw 'Text limit exceeded'};$output.Write($buffer,0,$n)}
 }finally{$input.Dispose();$output.Dispose()}
}
}finally{$zip.Dispose()}
)PS";
        HANDLE file=CreateFileW(script.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE){result.error=L"Cannot stage archive reader";return result;}DWORD wrote=0;WriteFile(file,code.data(),(DWORD)code.size(),&wrote,nullptr);CloseHandle(file);
        wchar_t windows[32768]{};GetWindowsDirectoryW(windows,(UINT)std::size(windows));const auto exe=std::wstring(windows)+L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
        std::wstring command=L"\""+exe+L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \""+script+L"\" \""+source+L"\" \""+dest+L"\"";STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION child{};
        if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,scratch.c_str(),&start,&child)){result.error=L"Archive reader could not start";return result;}
        CloseHandle(child.hThread);const auto began=GetTickCount64();DWORD wait=WAIT_TIMEOUT;
        while(GetTickCount64()-began<30000){wait=WaitForSingleObject(child.hProcess,50);if(wait==WAIT_OBJECT_0||(keepGoing&&!keepGoing()))break;}
        DWORD exit=1;if(wait==WAIT_OBJECT_0)GetExitCodeProcess(child.hProcess,&exit);else {TerminateProcess(child.hProcess,1);WaitForSingleObject(child.hProcess,2000);}CloseHandle(child.hProcess);
        if(wait!=WAIT_OBJECT_0||exit){result.error=L"Cannot read this package; use an INI, RMSKIN or ZIP containing skin text files.";return result;}boundary=dest;
        std::error_code ec;for(const auto &entry:std::filesystem::recursive_directory_iterator(dest,ec))if(entry.is_regular_file()&&Lower(entry.path().extension().wstring())==L".ini"){files.push_back(entry.path());if(files.size()>=64)break;}
    }else {result.error=L"Supported files: INI, RMSKIN and ZIP";return result;}
    for(const auto &file:files){Values vars;vars[L"@"]=boundary+L"\\@Resources\\";vars[L"currentpath"]=file.parent_path().wstring()+L"\\";vars[L"rootconfigpath"]=boundary+L"\\";
        auto parent=file.parent_path();for(int n=0;n<8;++n){if(std::filesystem::is_directory(parent/L"@Resources")){vars[L"@"]=(parent/L"@Resources").wstring()+L"\\";break;}if(parent.wstring()==boundary||parent==parent.parent_path())break;parent=parent.parent_path();}
        std::wstring text;std::set<std::wstring> seen;Component component;std::wstring why;
        const bool read=Includes(file.wstring(),boundary,vars,seen,&text);
        if(read&&ConvertText(text,file.stem().wstring(),&component,&why)){component.source=std::filesystem::relative(file,boundary).wstring();result.components.push_back(std::move(component));}
        else if(result.rejected.size()<20)result.rejected.push_back(file.filename().wstring()+L": "+(read?why:L"include path, encoding or size is not supported"));
    }return result;
}
}
