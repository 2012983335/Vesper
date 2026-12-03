#include "rainmeter.h"
#include "animelogon/clock.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/skin.h"
#include "animelogon/skinimage.h"
#include "animelogon/sha256.h"
#include <wincodec.h>
#include <wrl/client.h>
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
    std::vector<Section> sections;std::wistringstream in(text);std::wstring line;size_t current=0;
    while(std::getline(in,line)){
        line=Trim(line);if(line.empty()||line[0]==L';'||line[0]==0xFEFF)continue;
        if(line.front()==L'['&&line.back()==L']'){
            const auto name=Lower(Trim(line.substr(1,line.size()-2)));
            const auto found=std::find_if(sections.begin(),sections.end(),[&](const Section &section){return section.name==name;});
            current=(size_t)(found-sections.begin());
            if(found==sections.end())sections.push_back({name,{}});
            continue;
        }
        const auto equal=line.find(L'=');
        if(equal!=line.npos&&!sections.empty())sections[current].values[Lower(Trim(line.substr(0,equal)))]=Trim(line.substr(equal+1));
    }
    return sections;
}
std::wstring KindOf(const std::vector<Section> &sections) {
    bool clock=false,image=false;
    for (const auto &section : sections) {
        const auto measure=Lower(Get(section.values,L"measure")), plugin=Lower(Get(section.values,L"plugin"));
        if (plugin.find(L"audiolevel")!=plugin.npos) return L"spectrum";
        if (measure==L"netin" || measure==L"netout") return L"network";
        if (measure==L"physicalmemory" || measure==L"memory") return L"memory";
        if (measure==L"cpu" || plugin.find(L"usagemonitor")!=plugin.npos || measure==L"sysinfo") return L"system";
        if (measure==L"nowplaying" || plugin.find(L"nowplaying")!=plugin.npos) return L"media";
        if (plugin.find(L"powerplugin")!=plugin.npos) return L"battery";
        clock=clock || measure==L"time";
        image=image || Lower(Get(section.values,L"meter"))==L"image";
    }
    return clock?L"clock":image?L"image":L"widget";
}
std::wstring ExpandValue(const std::wstring &text,const Values &vars,unsigned depth,unsigned &budget){
    if(depth>16||text.size()>4096)return L"#UNRESOLVED#";
    std::wstring result;
    for(size_t at=0;at<text.size();){
        size_t end=text.npos;std::wstring key;
        if(text[at]==L'['&&at+1<text.size()&&text[at+1]==L'#'){
            unsigned brackets=1;size_t cursor=at+2;
            for(;cursor<text.size();++cursor){if(text[cursor]==L'[')++brackets;else if(text[cursor]==L']'&&!--brackets)break;}
            if(cursor<text.size()){end=cursor;key=ExpandValue(text.substr(at+2,end-at-2),vars,depth+1,budget);}
        }else if(text[at]==L'#'){
            end=text.find(L'#',at+1);
            if(end!=text.npos)key=text.substr(at+1,end-at-1);
        }
        const auto value=vars.find(Lower(key));
        if(end!=text.npos&&value!=vars.end()){
            if(!budget)return L"#UNRESOLVED#";
            --budget;
            result+=ExpandValue(value->second,vars,depth+1,budget);at=end+1;
        }else result+=text[at++];
        if(result.size()>4096)return L"#UNRESOLVED#";
    }
    return result;
}
std::wstring Expand(const std::wstring &text,const Values &vars){unsigned budget=256;return ExpandValue(text,vars,0,budget);}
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
    if((value.size()==6||value.size()==8)&&std::all_of(value.begin(),value.end(),[](wchar_t c){return skinimage::Digit(c)>=0;}))value=L"#"+value;
    if(value[0]==L'#'&&(value.size()==7||value.size()==9)){*out=value;return true;}
    std::replace(value.begin(),value.end(),L',',L' ');std::wistringstream in(value);int r=0,g=0,b=0,a=255;if(!(in>>r>>g>>b))return false;in>>a;
    if(r<0||r>255||g<0||g>255||b<0||b>255||a<0||a>255)return false;*out=Format(L"#%02X%02X%02X%02X",r,g,b,a);return true;
}
bool TimeFormat(const std::wstring &value,std::wstring *out){
    static const std::map<wchar_t,const wchar_t*> tokens{{L'H',L"{time.hour}"},{L'I',L"{time.hour}"},{L'M',L"{time.minute}"},{L'S',L"{time.second}"},{L'p',L"{ampm}"},{L'A',L"{weekday}"},{L'a',L"{weekday.short}"},{L'B',L"{month}"},{L'b',L"{month.short}"},{L'm',L"{month.number}"},{L'd',L"{day.padded}"},{L'Y',L"{year}"},{L'y',L"{year.short}"}};
    out->clear();for(size_t n=0;n<value.size();++n){if(value[n]!=L'%'){*out+=value[n];continue;}if(++n>=value.size())return false;bool unpadded=value[n]==L'#';if(unpadded&&++n>=value.size())return false;if(value[n]==L'%'){*out+=L'%';continue;}auto it=tokens.find(value[n]);if(it==tokens.end())return false;*out+=unpadded&&value[n]==L'd'?L"{day}":it->second;}return true;
}
bool NativeValue(const Values &source,const Values &variables,std::wstring *out){
    const auto read=[&](const wchar_t *key){return Expand(Get(source,key),variables);};
    const auto type=Lower(read(L"measure"));
    if(source.count(L"substitute"))return false;
    if(type==L"time")return TimeFormat(Expand(Get(source,L"format",L"%H:%M:%S"),variables),out);
    const auto plugin=Lower(std::filesystem::path(read(L"plugin")).filename().wstring());
    if(type==L"plugin"&&(plugin==L"power"||plugin==L"powerplugin"||plugin==L"powerplugin.dll")&&Lower(read(L"powerstate"))==L"percent"){
        *out=L"{battery.percent}";return true;
    }
    if(type==L"nowplaying"||(type==L"plugin"&&(plugin==L"nowplaying"||plugin==L"nowplaying.dll"))){
        const std::map<std::wstring,std::wstring> fields{{L"title",L"{media.title}"},{L"artist",L"{media.artist}"},{L"album",L"{media.album}"},{L"position",L"{media.position}"},{L"duration",L"{media.duration}"}};
        const auto field=fields.find(Lower(read(L"playertype")));if(field==fields.end())return false;
        *out=field->second;return true;
    }
    return false;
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
bool PixelColor(const std::wstring &text,uint8_t (&pixel)[4]){
    std::wstring color;if(!Color(text,&color)||(color.size()!=7&&color.size()!=9))return false;
    unsigned rgba[4]{255,255,255,255};
    for(size_t k=0;k<(color.size()-1)/2;++k){const int a=skinimage::Digit(color[1+k*2]),b=skinimage::Digit(color[2+k*2]);if(a<0||b<0)return false;rgba[k]=a*16+b;}
    for(size_t k=0;k<3;++k)pixel[k]=(uint8_t)(rgba[2-k]*rgba[3]/255);
    pixel[3]=(uint8_t)rgba[3];return true;
}
// Static, axis-aligned path strokes become fixed pixels. Dynamic paths remain unsupported.
bool PathDecoration(const Values &values,unsigned *width,unsigned *height,std::wstring *pixels){
    struct Segment {double x,y,endX,endY,stroke;uint8_t color[4];};
    std::vector<Segment> segments;double right=0,bottom=0;
    auto point=[](std::wstring value,double *x,double *y){const auto comma=value.find(L',');return comma!=value.npos&&Numeric(Trim(value.substr(0,comma)),x)&&Numeric(Trim(value.substr(comma+1)),y)&&*x>=0&&*y>=0&&*x<510&&*y<510;};
    for(unsigned i=1;i<=8;++i){
        const auto key=i==1?L"shape":L"shape"+std::to_wstring(i);const auto found=values.find(key);if(found==values.end())break;
        std::wistringstream options(found->second);std::wstring option;
        if(!std::getline(options,option,L'|'))return false;option=Trim(option);
        if(Lower(option).rfind(L"path ",0)!=0)return false;
        const auto path=values.find(Lower(Trim(option.substr(5))));if(path==values.end())return false;
        Segment style{};style.stroke=1;style.color[3]=255;bool clearFill=false;
        while(std::getline(options,option,L'|')){
            option=Trim(option);const auto lower=Lower(option);
            if(lower.rfind(L"strokewidth ",0)==0){if(!Numeric(Trim(option.substr(12)),&style.stroke)||style.stroke<=0||style.stroke>8)return false;}
            else if(lower.rfind(L"stroke color ",0)==0){if(!PixelColor(Trim(option.substr(13)),style.color))return false;}
            else if(lower.rfind(L"fill color ",0)==0){uint8_t color[4]{};if(!PixelColor(Trim(option.substr(11)),color)||color[3])return false;clearFill=true;}
            else return false;
        }
        if(!clearFill)return false;
        std::wistringstream commands(path->second);std::wstring command;double x=0,y=0;
        if(!std::getline(commands,command,L'|')||!point(Trim(command),&x,&y))return false;
        while(std::getline(commands,command,L'|')){
            command=Trim(command);if(Lower(command).rfind(L"lineto ",0)!=0)return false;
            double endX=0,endY=0;if(!point(Trim(command.substr(7)),&endX,&endY)||(x!=endX&&y!=endY))return false;
            style.x=x;style.y=y;style.endX=endX;style.endY=endY;segments.push_back(style);
            if(segments.size()>64)return false;
            right=std::max(right,std::max(x,endX)+style.stroke);bottom=std::max(bottom,std::max(y,endY)+style.stroke);x=endX;y=endY;
        }
    }
    if(segments.empty())return false;
    *width=(unsigned)std::ceil(right)+1;*height=(unsigned)std::ceil(bottom)+1;
    if(*width>512||*height>512)return false;
    std::vector<uint8_t> raw(size_t(*width)*(*height)*4);
    for(const auto &line:segments){
        const int radius=(int)std::floor(line.stroke/2);
        const int left=std::max(0,(int)std::lround(std::min(line.x,line.endX))-radius);
        const int top=std::max(0,(int)std::lround(std::min(line.y,line.endY))-radius);
        const int lastX=std::min((int)*width-1,(int)std::lround(std::max(line.x,line.endX))+radius);
        const int lastY=std::min((int)*height-1,(int)std::lround(std::max(line.y,line.endY))+radius);
        for(int y=top;y<=lastY;++y)for(int x=left;x<=lastX;++x)std::copy(std::begin(line.color),std::end(line.color),raw.begin()+(size_t(y)*(*width)+x)*4);
    }
    *pixels=skinimage::Encode(raw);return !pixels->empty();
}
bool Decoration(const std::wstring &path,unsigned *width,unsigned *height,double *naturalWidth,double *naturalHeight,const std::wstring &tint,std::wstring *pixels) {
    using Microsoft::WRL::ComPtr;
    const HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    struct ComScope {bool owned;~ComScope(){if(owned)CoUninitialize();}} scope{SUCCEEDED(init)};
    ComPtr<IWICImagingFactory> factory;ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaled;ComPtr<IWICFormatConverter> converted;
    std::vector<uint8_t> source;if(!secure::ReadFileBytes(path,&source,8*1024*1024)||source.empty())return false;
    ComPtr<IWICStream> stream;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))||
       FAILED(factory->CreateStream(&stream))||FAILED(stream->InitializeFromMemory(source.data(),(DWORD)source.size()))||
       FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder))||FAILED(decoder->GetFrame(0,&frame)))return false;
    UINT w=0,h=0;if(FAILED(frame->GetSize(&w,&h))||!w||!h||w>8192||h>8192||uint64_t(w)*h>16777216)return false;
    *naturalWidth=w;*naturalHeight=h;
    const double factor=std::min(1.,512./std::max(w,h));
    *width=std::max(1u,(unsigned)std::lround(w*factor));*height=std::max(1u,(unsigned)std::lround(h*factor));
    if(FAILED(factory->CreateBitmapScaler(&scaled))||FAILED(scaled->Initialize(frame.Get(),*width,*height,WICBitmapInterpolationModeFant))||
       FAILED(factory->CreateFormatConverter(&converted))||FAILED(converted->Initialize(scaled.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return false;
    std::vector<uint8_t> raw(size_t(*width)*(*height)*4);
    if(FAILED(converted->CopyPixels(nullptr,*width*4,(UINT)raw.size(),raw.data())))return false;
    std::wstring color;if(!Color(tint,&color))return false;
    if(color.size()!=7&&color.size()!=9)return false;
    unsigned rgba[4]{255,255,255,255};
    for(size_t k=0;k<(color.size()-1)/2;++k){const int a=skinimage::Digit(color[1+k*2]),b=skinimage::Digit(color[2+k*2]);if(a<0||b<0)return false;rgba[k]=a*16+b;}
    for(size_t at=0;at<raw.size();at+=4){for(size_t k=0;k<3;++k)raw[at+k]=(uint8_t)(unsigned(raw[at+k])*rgba[2-k]*rgba[3]/65025);raw[at+3]=(uint8_t)(unsigned(raw[at+3])*rgba[3]/255);}
    *pixels=skinimage::Encode(raw);return !pixels->empty();
}
}
static bool Convert(const std::wstring &ini,const std::wstring &name,const std::wstring &boundaryRoot,const std::wstring &directory,Component *out,std::wstring *why,const Values &external={},const std::function<bool()> &keepGoing={}){
    auto sections=Parse(ini);if(sections.size()>512){*why=L"too many sections";return false;}
    std::map<std::wstring,Values> table;for(const auto &s:sections)table[s.name]=s.values;
    auto vars=external;for(const auto &[key,value]:table[L"variables"])vars[key]=value;
    auto resolve=[&](const std::wstring &v){return Expand(v,vars);};
    std::set<std::wstring> wordClocks;
    for(const auto &section:sections){
        if(Lower(Get(section.values,L"measure"))!=L"script"||boundaryRoot.empty())continue;
        const auto path=Full((std::filesystem::path(directory)/resolve(Get(section.values,L"scriptfile"))).wstring());
        if(Lower(path).rfind(Lower(Full(boundaryRoot)+L"\\"),0)!=0)continue;
        std::wstring script;if(!Decode(path,&script)||script.size()>8192)continue;
        script.erase(std::remove(script.begin(),script.end(),L'\r'),script.end());const auto bytes=ToUtf8(Trim(script));
        // Only this verified Refract script writes the supported phrase to MeterData.
        // A filename alone is never enough to treat an arbitrary Lua file as a clock.
        if(Sha256Of(bytes.data(),bytes.size())==L"adc162b3e8780535771015c28fe41ab6f33e5377e25f2b39fc8530d4ae2bceb8")wordClocks.insert(section.name);
    }
    struct Meter {std::wstring text,text2,label,font,color,align,weight,style,casing,pixels;unsigned imageWidth=0,imageHeight=0;double x=0,y=0,width=0,height=0,px=0;};
    std::vector<Meter> meters;int skipped=0;bool hasData=false;double previousX=0,previousY=0,previousW=0,previousH=0;
    bool runtime=false;for(const auto &section:sections){const auto measure=Lower(Get(section.values,L"measure"));if(measure==L"plugin"||measure==L"script")runtime=true;}
    for(const auto &section:sections){auto values=section.values;if(!values.count(L"meter"))continue;
        if(keepGoing&&!keepGoing())return false;
        vars[L"currentsection"]=section.name;
        Values merged;std::wistringstream styles(resolve(Get(values,L"meterstyle")));std::wstring style;
        while(std::getline(styles,style,L'|'))for(const auto &[k,v]:table[Lower(Trim(style))])merged[k]=v;
        for(const auto &[k,v]:values)merged[k]=v;for(auto &[k,v]:merged)v=resolve(v);
        if(Lower(Get(merged,L"hidden",L"0"))==L"1")continue;
        const auto kind=Lower(Get(merged,L"meter"));
        if(kind==L"image"||kind==L"shape") {
            Meter image;bool hitArea=false;const auto filename=Get(merged,L"imagename");
            const auto path=Full((std::filesystem::path(directory)/filename).wstring());
            const auto boundary=Lower(Full(boundaryRoot)+L"\\");
            const auto extension=Lower(std::filesystem::path(path).extension().wstring());
            if(merged.count(L"container")){++skipped;continue;}
            if(kind==L"shape"){
                if(!PathDecoration(merged,&image.imageWidth,&image.imageHeight,&image.pixels)){++skipped;continue;}
                image.width=image.imageWidth;image.height=image.imageHeight;
            }else if(filename.empty()&&merged.count(L"solidcolor")&&!merged.count(L"solidcolor2")&&!merged.count(L"measurename")){
                uint8_t pixel[4]{};if(!PixelColor(Get(merged,L"solidcolor"),pixel)){++skipped;continue;}
                hitArea=pixel[3]<=1;
                image.imageWidth=image.imageHeight=1;image.width=image.height=1;
                image.pixels=skinimage::Encode(std::vector<uint8_t>(std::begin(pixel),std::end(pixel)));
            }else if(boundaryRoot.empty()||filename.empty()||filename.find_first_of(L"[]#")!=filename.npos||
               (extension!=L".png"&&extension!=L".jpg"&&extension!=L".jpeg"&&extension!=L".bmp")||
               Lower(path).rfind(boundary,0)!=0||merged.count(L"measurename")||merged.count(L"imagerotate")||merged.count(L"imagecrop")||merged.count(L"imagematrix")||
               !Decoration(path,&image.imageWidth,&image.imageHeight,&image.width,&image.height,Get(merged,L"imagetint"),&image.pixels)){++skipped;continue;}
            double width=0,height=0;
            if(merged.count(L"w")&&(!Numeric(Get(merged,L"w"),&width)||width<=0)){++skipped;continue;}
            if(merged.count(L"h")&&(!Numeric(Get(merged,L"h"),&height)||height<=0)){++skipped;continue;}
            if(width>0&&height<=0)height=width*image.height/image.width;
            if(height>0&&width<=0)width=height*image.width/image.height;
            if(width>0){image.width=width;image.height=height;}
            auto position=[&](const wchar_t *key,double previous,double extent,double *target){
                auto value=Get(merged,key,L"0");bool relative=!value.empty()&&(value.back()==L'r'||value.back()==L'R');bool edge=relative&&value.back()==L'R';if(relative)value.pop_back();double n=0;
                if(!Numeric(value,&n))return false;*target=n+(relative?previous+(edge?extent:0):0);return true;};
            if(!position(L"x",previousX,previousW,&image.x)||!position(L"y",previousY,previousH,&image.y)){++skipped;continue;}
            image.align=L"left";image.px=108;image.label=L"装饰";
            if(merged.count(L"imagealpha")){double alpha=0;if(!Numeric(Get(merged,L"imagealpha"),&alpha)||alpha<0||alpha>255){++skipped;continue;}image.color=Format(L"%.5f",alpha/255.);}
            previousX=image.x;previousY=image.y;previousW=image.width;previousH=image.height;
            if(hitArea)continue; // Rainmeter uses alpha 0/1 rectangles only to receive mouse input.
            meters.push_back(std::move(image));continue;
        }
        if(kind!=L"string"){++skipped;continue;}
        Meter m;bool supported=true,usesData=false;std::wstring text=Get(merged,L"text",L"%1");if(text.empty())continue;
        for(int n=1;n<=8;++n){const auto key=n==1?L"measurename":L"measurename"+std::to_wstring(n);const auto field=Lower(Get(merged,key.c_str()));
            if(field.empty())continue;const auto &source=table[field];std::wstring fill;
            const auto token=L"%"+std::to_wstring(n);
            if(text.find(token)==text.npos&&Lower(text).find(L"["+field+L"]")==text.npos)continue;
            if(section.name==L"meterdata"&&wordClocks.count(field))fill=L"{time.words.en}";
            else if(!NativeValue(source,vars,&fill)){supported=false;break;}
            usesData=true;for(size_t at=0;(at=text.find(token,at))!=text.npos;){
                if(at+token.size()<text.size()&&iswdigit(text[at+token.size()])){at+=token.size();continue;}
                text.replace(at,token.size(),fill);at+=fill.size();
            }
            for(const auto &token2:{L"["+field+L"]",L"["+Get(merged,key.c_str())+L"]"})for(size_t at=0;(at=text.find(token2,at))!=text.npos;at+=fill.size())text.replace(at,token2.size(),fill);
        }
        for(size_t count=0;count<16&&supported;++count){
            const auto begin=text.find(L'[');if(begin==text.npos)break;
            const auto end=text.find(L']',begin);if(end==text.npos){supported=false;break;}
            auto key=Lower(text.substr(begin+1,end-begin-1));if(!key.empty()&&key.front()==L'&')key.erase(0,1);
            const auto found=table.find(key);std::wstring value;
            if(found==table.end()||!NativeValue(found->second,vars,&value)){supported=false;break;}
            text.replace(begin,end-begin+1,value);usesData=true;
        }
        bool unresolved=false;for(size_t at=0;(at=text.find(L'%',at))!=text.npos;++at)if(at+1<text.size()&&iswdigit(text[at+1]))unresolved=true;
        if(!supported||unresolved||text.find(L'[')!=text.npos||text.find(L'#')!=text.npos||text.size()>skin::kMaxTemplate){++skipped;continue;}
        if(!usesData){if(merged.count(L"leftmouseupaction")||merged.count(L"leftmousedownaction")){++skipped;continue;}}
        m.text=text;m.font=Get(merged,L"fontface",L"Segoe UI");m.align=Lower(Get(merged,L"stringalign",L"left"));
        if(text.find(L"{time.")!=text.npos)m.label=L"时间";
        else if(usesData&&text.find(L"{battery.")==text.npos&&text.find(L"{media.")==text.npos)m.label=L"日期";
        if(text==L"{time.words.en}"){m.text=L"{time.words.en.lead}";m.text2=L"{time.words.en.tail}";}
        double vertical=0;
        for(const auto &[suffix,fraction]:std::vector<std::pair<std::wstring,double>>{{L"center",.5},{L"bottom",1.}}){
            if(m.align.size()>suffix.size()&&m.align.compare(m.align.size()-suffix.size(),suffix.size(),suffix)==0){m.align.resize(m.align.size()-suffix.size());vertical=fraction;break;}
        }
        if(m.font.size()>128||(m.align!=L"left"&&m.align!=L"center"&&m.align!=L"right")){++skipped;continue;}
        const auto weight=Lower(Get(merged,L"stringstyle"));m.weight=weight.find(L"bold")!=weight.npos?L"bold":L"regular";m.style=weight.find(L"italic")!=weight.npos?L"italic":L"normal";
        m.casing=Lower(Get(merged,L"stringcase",L"none"));if(m.casing!=L"upper"&&m.casing!=L"lower")m.casing=L"none";
        double points=11;if(!Numeric(Get(merged,L"fontsize",L"11"),&points)||points<1||points>300||!Color(Get(merged,L"fontcolor"),&m.color)){++skipped;continue;}m.px=points*96/72;
        auto coordinate=[&](std::wstring value,double previous,double extent,double *result){bool relative=false,edge=false;if(!value.empty()&&(value.back()==L'r'||value.back()==L'R')){relative=true;edge=value.back()==L'R';value.pop_back();}double n=0;if(!Numeric(value.empty()?L"0":value,&n))return false;*result=n+(relative?previous+(edge?extent:0):0);return true;};
        if(!coordinate(Get(merged,L"x",L"0"),previousX,previousW,&m.x)||!coordinate(Get(merged,L"y",L"0"),previousY,previousH,&m.y)){++skipped;continue;}
        SYSTEMTIME now{};GetLocalTime(&now);const auto snapshot=data::Sample(0);data::Context context;context.snapshot=&snapshot;
        const auto sample=FillText(m.text,StandardFormat(L"en-US"),ClockStyle{},now,&context);
        HDC dc=CreateCompatibleDC(nullptr);HFONT font=CreateFontW(-(int)std::lround(m.px),0,0,0,m.weight==L"bold"?FW_BOLD:FW_NORMAL,m.style==L"italic",FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,m.font.c_str());
        auto old=SelectObject(dc,font);SIZE size{};GetTextExtentPoint32W(dc,sample.c_str(),(int)sample.size(),&size);
        if(!m.text2.empty()){const auto second=FillText(m.text2,StandardFormat(L"en-US"),ClockStyle{},now,&context);SIZE extent{};GetTextExtentPoint32W(dc,second.c_str(),(int)second.size(),&extent);size.cx=std::max(size.cx,extent.cx);size.cy+=extent.cy;}
        SelectObject(dc,old);DeleteObject(font);DeleteDC(dc);
        m.width=std::max(1.,(double)size.cx);m.height=std::max(m.px,(double)size.cy);m.y-=m.height*vertical;previousX=m.x;previousY=m.y;previousW=m.width;previousH=m.height;
        meters.push_back(m);hasData=hasData||usesData;
    }
    while(meters.size()>skin::kMaxPanels){
        const auto decoration=std::find_if(meters.begin(),meters.end(),[](const Meter &m){return !m.pixels.empty();});
        if(decoration==meters.end())break;
        meters.erase(decoration);++skipped;
    }
    if(!hasData||meters.empty()||meters.size()>skin::kMaxPanels){*why=meters.size()>skin::kMaxPanels?L"limit":runtime?L"runtime":L"clock";return false;}
    double left=1e9,right=-1e9,top=1e9;for(const auto &m:meters){double x=m.x-(m.align==L"center"?m.width/2:m.align==L"right"?m.width:0);left=std::min(left,x);right=std::max(right,x+m.width);top=std::min(top,m.y);}
    Component converted;converted.name=Get(table[L"metadata"],L"name",name.c_str());converted.author=Get(table[L"metadata"],L"author");const auto license=Get(table[L"metadata"],L"license");if(!license.empty())converted.author+=(converted.author.empty()?L"":L" | ")+license;
    converted.name=converted.name.substr(0,skin::kMaxLabel);converted.author=converted.author.substr(0,128);converted.note=skipped?std::to_wstring(skipped):L"";
    xml::Element root{L"component",{{L"format",L"1"},{L"name",converted.name},{L"author",converted.author}}};
    for(const auto &m:meters){const double base=std::clamp(m.px/10.8,1.,50.);xml::Element panel{L"panel",{{L"anchor",L"top"},{L"align",m.align},{L"size",Format(L"%.4f",base)},{L"margin",L"7"},{L"offset-x",Format(L"%.4f",std::clamp((m.x-(left+right)/2)/19.2,-50.,50.))},{L"offset-y",Format(L"%.4f",std::clamp((m.y-top)/10.8,-50.,50.))}}};
        if(!m.label.empty())panel.attributes.push_back({L"label",m.label});
        if(!m.pixels.empty()) {
            if(!m.color.empty())panel.attributes.push_back({L"opacity",m.color});
            xml::Element image{L"image",{{L"width",std::to_wstring(m.imageWidth)},{L"height",std::to_wstring(m.imageHeight)},
                {L"display-width",Format(L"%.4f",m.width/108)},{L"display-height",Format(L"%.4f",m.height/108)},{L"pixels",m.pixels}}};
            panel.children.push_back(std::move(image));root.children.push_back(std::move(panel));continue;
        }
        for(const auto &value:{m.text,m.text2})if(!value.empty()){
            xml::Element text{L"text",{{L"value",value},{L"font",m.font},{L"color",m.color},{L"weight",m.weight},{L"style",m.style},{L"case",m.casing},{L"size",Format(L"%.4f",m.px/(base*10.8))}}};
            xml::Element line{L"line"};line.children.push_back(std::move(text));panel.children.push_back(std::move(line));
        }
        root.children.push_back(std::move(panel));
    }
    skin::Skin parsed;
    while(!skin::Parse(xml::Write(root),&parsed,why)){
        const auto decoration=std::find_if(root.children.begin(),root.children.end(),[](const xml::Element &panel){return !panel.children.empty()&&panel.children.front().name==L"image";});
        if(decoration==root.children.end()){*why=L"limit";return false;}
        root.children.erase(decoration);++skipped;
    }
    converted.note=skipped?std::to_wstring(skipped):L"";
    converted.xml=skin::Normalize(parsed);*out=std::move(converted);return true;
}
bool ConvertText(const std::wstring &ini,const std::wstring &name,Component *out,std::wstring *why){return Convert(ini,name,L"",L"",out,why);}
Scan Read(const std::wstring &input,const std::wstring &scratch,const std::function<bool()> &keepGoing,bool preserveRuntime){
    const auto source=Full(input);
    const auto staging=Full(scratch);
    Scan result;std::vector<std::filesystem::path> files;const auto extension=Lower(std::filesystem::path(source).extension().wstring());
    std::error_code sourceError;
    if (!std::filesystem::is_regular_file(source,sourceError)) {result.error=L"Skin source file is missing or unreadable.";return result;}
    std::wstring boundary;
    if(extension==L".ini"){files.push_back(source);boundary=std::filesystem::path(source).parent_path().wstring();
        auto candidate=std::filesystem::path(boundary);for(int n=0;n<8&&!candidate.empty();++n){if(std::filesystem::is_directory(candidate/L"@Resources")){boundary=candidate.wstring();break;}auto parent=candidate.parent_path();if(parent==candidate)break;candidate=parent;}}
    else if(extension==L".rmskin"||extension==L".zip"){
        const auto script=staging+L"\\unpack.ps1",dest=staging+L"\\skins";paths::CreateDirectories(dest);
        const std::string code=R"PS(param([string]$Archive,[string]$Destination,[switch]$PreserveRuntime)
$ErrorActionPreference='Stop'
[AppContext]::SetSwitch('Switch.System.IO.UseLegacyPathHandling',$false)
[AppContext]::SetSwitch('Switch.System.IO.BlockLongPaths',$false)
Add-Type -AssemblyName System.IO.Compression.FileSystem
$budget=@{count=0;bytes=0;entries=0}
function Native-Path([string]$Path){
 if($Path.StartsWith('\\?\')){return $Path}
 if($Path.StartsWith('\\')){return '\\?\UNC\'+$Path.Substring(2)}
 return '\\?\'+$Path
}
function Expand-SkinArchive([string]$File,[string]$Folder,[int]$Depth){
 if($Depth -gt 3 -or ([IO.FileInfo](Native-Path $File)).Length -gt 134217728){throw 'Archive limit exceeded'}
 $root=[IO.Path]::GetFullPath($Folder).TrimEnd('\')+'\'
 $zip=[IO.Compression.ZipFile]::OpenRead((Native-Path $File))
 try{foreach($entry in $zip.Entries){
  if((++$budget.entries) -gt 4096){throw 'Too many archive entries'}
  $ext=[IO.Path]::GetExtension($entry.FullName).ToLowerInvariant()
  if(!$entry.Name){continue}
  if(!$PreserveRuntime -and $ext -notin '.ini','.inc','.lua','.png','.jpg','.jpeg','.bmp','.rmskin','.zip'){continue}
  $nested=$ext -in '.rmskin','.zip'
  $limit=if($PreserveRuntime){134217728}elseif($nested){33554432}elseif($ext -in '.ini','.inc','.lua'){524288}else{8388608}
  if((++$budget.count) -gt 1024 -or $entry.Length -gt $limit){throw 'File limit exceeded'}
  $name=$entry.FullName.Replace('/','\')
  if($name.Contains(':')){throw 'Invalid archive path'}
  $target=[IO.Path]::GetFullPath([IO.Path]::Combine($root,$name))
  if(!$target.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid archive path'}
  [IO.Directory]::CreateDirectory((Native-Path ([IO.Path]::GetDirectoryName($target))))|Out-Null
  $input=$entry.Open();$output=$null
  try{
   $output=[IO.File]::Open((Native-Path $target),[IO.FileMode]::CreateNew)
   $buffer=New-Object byte[] 8192;$written=0
   while(($n=$input.Read($buffer,0,$buffer.Length)) -gt 0){
    $written+=$n;$budget.bytes+=$n
    if($written -gt $limit -or $budget.bytes -gt $(if($PreserveRuntime){536870912}else{67108864})){throw 'Expanded size limit exceeded'}
    $output.Write($buffer,0,$n)
   }
  }finally{$input.Dispose();if($output){$output.Dispose()}}
  if($nested){Expand-SkinArchive $target ($target+'.contents') ($Depth+1)}
 }}finally{$zip.Dispose()}
}
try { Expand-SkinArchive $Archive $Destination 0 }
catch { [IO.File]::WriteAllText($Destination+'.error.txt',$_.Exception.Message);exit 1 }
)PS";
        HANDLE file=CreateFileW(script.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE){result.error=L"Cannot stage archive reader";return result;}DWORD wrote=0;WriteFile(file,code.data(),(DWORD)code.size(),&wrote,nullptr);CloseHandle(file);
        wchar_t windows[32768]{};GetWindowsDirectoryW(windows,(UINT)std::size(windows));const auto exe=std::wstring(windows)+L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
        std::wstring command=L"\""+exe+L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \""+script+L"\" \""+source+L"\" \""+dest+L"\"";if(preserveRuntime)command+=L" -PreserveRuntime";STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION child{};
        if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,staging.c_str(),&start,&child)){result.error=L"Archive reader could not start";return result;}
        CloseHandle(child.hThread);const auto began=GetTickCount64();DWORD wait=WAIT_TIMEOUT;
        while(GetTickCount64()-began<30000){wait=WaitForSingleObject(child.hProcess,50);if(wait==WAIT_OBJECT_0||(keepGoing&&!keepGoing()))break;}
        DWORD exit=1;if(wait==WAIT_OBJECT_0)GetExitCodeProcess(child.hProcess,&exit);else {TerminateProcess(child.hProcess,1);WaitForSingleObject(child.hProcess,2000);}CloseHandle(child.hProcess);
        if(wait!=WAIT_OBJECT_0||exit){
            result.error=L"Cannot read this package; use an INI, RMSKIN or ZIP containing skin text files.";
            std::wstring detail;if(Decode(dest+L".error.txt",&detail)&&!detail.empty())result.error+=L" "+detail.substr(0,512);
            return result;
        }
        boundary=dest.rfind(L"\\\\?\\",0)==0?dest:dest.rfind(L"\\\\",0)==0?L"\\\\?\\UNC\\"+dest.substr(2):L"\\\\?\\"+dest;
        std::error_code ec;for(const auto &entry:std::filesystem::recursive_directory_iterator(boundary,ec))if(entry.is_regular_file()&&Lower(entry.path().extension().wstring())==L".ini"&&Lower(entry.path().filename().wstring())!=L"rmskin.ini")files.push_back(entry.path());
    }else {result.error=L"Supported files: INI, RMSKIN and ZIP";return result;}
    std::sort(files.begin(),files.end());
    for(const auto &file:files){if(keepGoing&&!keepGoing())return result;
        if (preserveRuntime) {
            std::wstring originalText;
            if (Decode(file.wstring(), &originalText)) {
                const auto sections = Parse(originalText);
                const bool isSkin = std::any_of(sections.begin(), sections.end(), [](const Section &section) {
                    return Lower(section.name) == L"rainmeter";
                });
                if (isSkin && Lower(file.filename().wstring()) != L"rainmeter.ini") {
                    auto package=std::filesystem::path(boundary);
                    for(auto parent=file.parent_path();parent!=package&&parent!=parent.parent_path();parent=parent.parent_path())
                        if(Lower(parent.filename().wstring())==L"skins"){package=parent.parent_path();break;}
                    result.originals.push_back({file.parent_path().filename().wstring() + L" / " + file.stem().wstring(),
                        std::filesystem::relative(file,package).wstring(), file.wstring(), package.wstring(),KindOf(sections)});
                    result.originals.back().auxiliary=IsAuxiliaryConfig(result.originals.back().source);
                    for (const auto &section : sections) if (section.name==L"metadata") {
                        const auto title=Get(section.values,L"name");
                        if (!title.empty()) result.originals.back().name=title;
                        result.originals.back().information=Get(section.values,L"information").substr(0,2048);
                    }
                }
            }
        }
        Values vars;vars[L"@"]=boundary+L"\\@Resources\\";vars[L"currentpath"]=file.parent_path().wstring()+L"\\";vars[L"rootconfigpath"]=boundary+L"\\";
        auto parent=file.parent_path();for(int n=0;n<16;++n){if(std::filesystem::is_directory(parent/L"@Resources")){vars[L"@"]=(parent/L"@Resources").wstring()+L"\\";vars[L"rootconfigpath"]=parent.wstring()+L"\\";break;}if(parent.wstring()==boundary||parent==parent.parent_path())break;parent=parent.parent_path();}
        std::wstring text;std::set<std::wstring> seen;Component component;std::wstring why;
        const bool read=Includes(file.wstring(),boundary,vars,seen,&text);
        if(read&&Convert(text,file.parent_path().filename().wstring()+L" / "+file.stem().wstring(),boundary,file.parent_path().wstring(),&component,&why,vars,keepGoing)){
            component.source=std::filesystem::relative(file,boundary).wstring();result.components.push_back(std::move(component));
        }else result.rejected.push_back(std::filesystem::relative(file,boundary).wstring()+L"|"+(read?why:L"include"));
    }
    if (preserveRuntime && !result.originals.empty()) {
        std::set<std::wstring> packages;
        for(const auto &skin:result.originals)packages.insert(skin.root);
        for(const auto &package:packages){
        std::wstring manifest;
        if (Decode((std::filesystem::path(package)/L"RMSKIN.ini").wstring(),&manifest)) {
            for (const auto &metadata : Parse(manifest)) {
                if (metadata.name!=L"rmskin" || Lower(Get(metadata.values,L"loadtype"))!=L"layout") continue;
                const auto name=std::filesystem::path(Get(metadata.values,L"load"));
                if (name.empty() || name.is_absolute() || name.has_parent_path()) continue;
                std::wstring layout;
                if (!Decode((std::filesystem::path(package)/L"Layouts"/name/L"Rainmeter.ini").wstring(),&layout)) continue;
                for (const auto &section : Parse(layout)) {
                    const auto active=Get(section.values,L"active");
                    wchar_t *end=nullptr;
                    const long variant=wcstol(active.c_str(),&end,10);
                    if (active.empty() || !end || *end || variant<=0) continue;
                    std::vector<OriginalSkin*> variants;
                    for (auto &skin : result.originals) {
                        if(skin.root!=package)continue;
                        auto config=std::filesystem::path(skin.source).parent_path();
                        if (Lower(config.wstring())==L"skins\\"+section.name) variants.push_back(&skin);
                    }
                    if ((size_t)variant>variants.size()) {result.layoutWarnings.push_back(section.name);continue;}
                    auto &skin=*variants[(size_t)variant-1];
                    const auto coordinate=[&](const wchar_t *key,double *value) {
                        const auto text=Get(section.values,key,L"0");
                        wchar_t *tail=nullptr;
                        const double number=wcstod(text.c_str(),&tail);
                        if (!tail || *tail || !std::isfinite(number) || number<0 || number>32768) return false;
                        *value=number;return true;
                    };
                    skin.layoutActive=coordinate(L"windowx",&skin.layoutX) && coordinate(L"windowy",&skin.layoutY);
                    if (!skin.layoutActive) result.layoutWarnings.push_back(section.name);
                }
            }
        }
        }
    }
    if(preserveRuntime && result.originals.empty() && result.components.empty())
        result.error=L"No Rainmeter skin configurations were found in this file or package.";
    return result;
}
}
