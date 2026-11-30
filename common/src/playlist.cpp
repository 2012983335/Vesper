#include "animelogon/playlist.h"
#include "animelogon/theme.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
#include <bcrypt.h>
#include <algorithm>
#include <sstream>
namespace animelogon::playlist {
namespace {
bool Mode(std::wstring_view m) { return m==L"lock-order"||m==L"lock-random"||m==L"interval"||m==L"time"||m==L"daylight"||m==L"week"; }
}
bool Valid(const Playlist &p) {
    if(p.name.empty()||p.name.size()>64||p.name.find_first_of(L"\r\n")!=std::wstring::npos||!Mode(p.mode)||p.minutes<1||p.minutes>10080||p.items.empty()||p.items.size()>256)return false;
    for(const auto &i:p.items)if(!IsThemeId(i.theme)||i.minute<0||i.minute>1439||i.days<1||i.days>127||i.period<0||i.period>3)return false;
    return true;
}
bool Read(std::wstring_view key,std::wstring_view value,Settings *s) {
    const auto dot=key.find(L'.');if(dot==key.npos)return false;
    const std::wstring id(key.substr(0,dot));const auto field=key.substr(dot+1);
    if(id.size()!=16||!IsThemeId(id)||(!s->playlists.count(id)&&s->playlists.size()>=32))return false;
    auto &p=s->playlists[id];long long n=0;
    if(field==L"name"){if(value.empty()||value.size()>64||value.find_first_of(L"\r\n")!=value.npos)return false;p.name=value;}
    else if(field==L"mode"){if(!Mode(value))return false;p.mode=value;}
    else if(field==L"minutes"){if(!ParseInt(value,&n)||n<1||n>10080)return false;p.minutes=(int)n;}
    else if(field==L"items"){
        std::vector<PlaylistItem> items;std::wistringstream input{std::wstring(value)};std::wstring row;
        while(std::getline(input,row,L';')){std::replace(row.begin(),row.end(),L',',L' ');std::wistringstream in(row);PlaylistItem i;std::wstring extra;if(!(in>>i.theme>>i.minute>>i.days>>i.period)||(in>>extra)||items.size()>=256)return false;items.push_back(i);}
        auto copy=p;copy.items=items;if(!Valid(copy))return false;p.items=std::move(items);
    }else return false;
    return true;
}
std::wstring Write(const Settings &s){
    std::wstring out=L"active_playlist = "+s.activePlaylist+L"\r\n";
    for(const auto &[id,p]:s.playlists){const auto key=L"playlist."+id+L".";
        out+=key+L"name = "+p.name+L"\r\n"+key+L"mode = "+p.mode+L"\r\n"+key+L"minutes = "+std::to_wstring(p.minutes)+L"\r\n"+key+L"items = ";
        for(size_t n=0;n<p.items.size();++n){const auto &i=p.items[n];if(n)out+=L";";out+=i.theme+L","+std::to_wstring(i.minute)+L","+std::to_wstring(i.days)+L","+std::to_wstring(i.period);}out+=L"\r\n";
    }return out;
}
std::wstring Choose(const Playlist &p,const SYSTEMTIME &t,long long now,unsigned random,State *s){
    if(!Valid(p))return L"";
    const int minute=t.wHour*60+t.wMinute;std::vector<size_t> eligible;
    if(p.mode==L"time"){
        int start=-1;size_t chosen=0;int latest=-1;size_t last=0;
        for(size_t n=0;n<p.items.size();++n){int m=p.items[n].minute;if(m>latest){latest=m;last=n;}if(m<=minute&&m>=start){start=m;chosen=n;}}
        eligible.push_back(start<0?last:chosen);
    }else for(size_t n=0;n<p.items.size();++n){const auto &i=p.items[n];
        const int period=minute<360||minute>=1200?3:minute<720?0:minute<960?1:2;
        if((p.mode!=L"daylight"||i.period==period)&&(p.mode!=L"week"||(i.days&(1<<t.wDayOfWeek))))eligible.push_back(n);
    }
    if(eligible.empty())return L"";
    size_t pick=0;
    if(p.mode==L"lock-order")pick=(size_t)(s->index+1)%eligible.size();
    else if(p.mode==L"lock-random"){
        std::vector<size_t> pool;for(size_t n:eligible)if(p.items[n].theme!=s->theme)pool.push_back(n);
        if(!pool.empty()){size_t n=pool[random%pool.size()];s->index=(long long)n;s->theme=p.items[n].theme;return s->theme;}
    }else if(p.mode==L"interval")pick=(size_t)(std::max(0ll,now-s->since)/(p.minutes*60ll))%eligible.size();
    else if(p.mode==L"week"||p.mode==L"daylight")pick=(size_t)((now+8*3600)/86400)%eligible.size();
    s->index=(long long)eligible[pick];s->theme=p.items[eligible[pick]].theme;return s->theme;
}
std::wstring LastSelection(const Settings &settings){
    if(settings.activePlaylist.empty())return L"";
    std::vector<uint8_t> bytes;State state;
    if(!secure::ReadFileBytes(paths::DataDir()+L"\\playlist-state.ini",&bytes,4096))return L"";
    std::wistringstream in(FromUtf8(std::string_view((const char*)bytes.data(),bytes.size())));in>>state.id>>state.mode>>state.index>>state.since>>state.theme;
    const auto it=settings.playlists.find(settings.activePlaylist);
    if(it==settings.playlists.end()||state.id!=it->first||state.mode!=it->second.mode)return L"";
    for(const auto &i:it->second.items)if(i.theme==state.theme)return state.theme;
    return L"";
}
std::wstring NextLock(const Settings &settings){
    const auto it=settings.playlists.find(settings.activePlaylist);if(it==settings.playlists.end())return L"";
    Playlist p=it->second;const auto themes=ListThemes();
    if(!Valid(p))return L"";
    const auto path=paths::DataDir()+L"\\playlist-state.ini";std::vector<uint8_t> bytes;State state;
    if(secure::ReadFileBytes(path,&bytes,4096)){std::wistringstream in(FromUtf8(std::string_view((const char*)bytes.data(),bytes.size())));in>>state.id>>state.mode>>state.index>>state.since>>state.theme;}
    FILETIME ft{};GetSystemTimeAsFileTime(&ft);ULARGE_INTEGER tick{};tick.LowPart=ft.dwLowDateTime;tick.HighPart=ft.dwHighDateTime;const long long now=tick.QuadPart/10000000;
    if(state.id!=settings.activePlaylist||state.mode!=p.mode||state.index< -1||state.index>255||state.since<=0||state.since>now){state={settings.activePlaylist,p.mode,L"",-1,now};}
    tick.QuadPart+=8ull*3600*10000000;ft.dwLowDateTime=tick.LowPart;ft.dwHighDateTime=tick.HighPart;SYSTEMTIME beijing{};FileTimeToSystemTime(&ft,&beijing);
    unsigned random=0;BCryptGenRandom(nullptr,(PUCHAR)&random,sizeof(random),BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    const auto selected=Choose(p,beijing,now,random,&state);
    state.theme=selected;
    const auto text=ToUtf8(state.id+L" "+state.mode+L" "+std::to_wstring(state.index)+L" "+std::to_wstring(state.since)+L" "+state.theme);
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file!=INVALID_HANDLE_VALUE){DWORD written=0;WriteFile(file,text.data(),(DWORD)text.size(),&written,nullptr);CloseHandle(file);}
    return std::any_of(themes.begin(),themes.end(),[&](const auto &t){return t.id==selected;})?selected:L"";
}
}
