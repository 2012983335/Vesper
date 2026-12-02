#include "rainmeter.h"
#include "rainmeterlive.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include "animelogon/bitmap.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <cstring>
// Real packages, four private workers at a time. Blank dependent/settings configs stay visible in the report.
int wmain(int argc,wchar_t **argv) {
    if (argc!=3) return 2;
    namespace fs=std::filesystem;
    using namespace animelogon;
    const fs::path work=fs::absolute(argv[2]);
    paths::UseSandbox(work.wstring());fs::create_directories(work);
    const auto scan=rainmeter::Read(argv[1],(work/L"scan").wstring(),{},true);
    if (!scan.error.empty() || scan.originals.empty()) return 3;
    auto live=std::make_unique<app::RainmeterLive>();
    size_t rendered=0;
    for (size_t first=0;first<scan.originals.size();first+=4) {
        std::vector<app::RainmeterEntry> entries;
        for (size_t i=first;i<scan.originals.size() && i<first+4;++i) {
            const auto &skin=scan.originals[i];
            entries.push_back({RandomHex(8),skin.name,L"default",skin.file,skin.root});
        }
        live->SetEntries(entries);
        const auto began=GetTickCount64();
        std::vector<rainmeter::Frame> frames(entries.size());
        std::vector<std::wstring> errors(entries.size());
        while (GetTickCount64()-began<25000) {
            bool complete=true;
            for (size_t i=0;i<entries.size();++i) {
                live->Read(entries[i].id,&frames[i],&errors[i]);
                if (frames[i].bgra.empty() && errors[i].empty()) complete=false;
            }
            if (complete) break;
            Sleep(100);
        }
        Sleep(2000); // Allow asynchronous providers to fill their first values, not just create a window.
        for (size_t i=0;i<entries.size();++i) live->Read(entries[i].id,&frames[i],&errors[i]);
        for (size_t i=0;i<entries.size();++i) {
            size_t visible=0;
            const auto &frame=frames[i];
            for (size_t p=0;p<frame.bgra.size();p+=4)
                if (frame.bgra[p] || frame.bgra[p+1] || frame.bgra[p+2]) ++visible;
            std::cout<<ToUtf8(scan.originals[first+i].source)<<"\t"<<frame.width<<'x'<<frame.height<<"\tvisible="<<visible
                <<"\t"<<ToUtf8(errors[i])<<'\n';
            if (visible) {
                ++rendered;
                const auto bmp=bitmap::Build(frame.width,frame.height,frame.bgra.data(),frame.bgra.size());
                std::ofstream file(work/(std::to_wstring(first+i)+L".bmp"),std::ios::binary);
                file.write((const char*)bmp.data(),bmp.size());
            }
        }
    }
    live.reset(); // Stop workers and preserve their engine logs before judging the run.
    size_t engineErrors=0;
    std::error_code directoryError;
    for (fs::directory_iterator it(work/L"LocalAppData"/L"Vesper"/L"rainmeter-working",directoryError),end;
         !directoryError && it!=end;it.increment(directoryError)) {
        if (it->path().extension()!=L".log") continue;
        std::ifstream input(it->path(),std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(input)),{});
        std::wstring text;
        if (bytes.size()>=2 && (unsigned char)bytes[0]==0xff && (unsigned char)bytes[1]==0xfe) {
            text.resize((bytes.size()-2)/2);memcpy(text.data(),bytes.data()+2,text.size()*2);
        } else text=FromUtf8(bytes);
        if (text.find(L"ERRO (")!=text.npos) {++engineErrors;std::cout<<"Engine error log: "<<ToUtf8(it->path().wstring())<<'\n';}
    }
    std::cout<<"Rendered nonblank "<<rendered<<" / "<<scan.originals.size()<<" configurations\n";
    if (engineErrors) return 5;
    return rendered==scan.originals.size()?0:4;
}
