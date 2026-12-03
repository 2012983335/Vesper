// Exercise an unmodified community package through the production reader and native renderer.
#include "rainmeter.h"
#include "rainmetersession.h"
#include "rainmeterruntime.h"
#include "animelogon/log.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include "animelogon/bitmap.h"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <fstream>
int wmain(int argc,wchar_t **argv) {
    if (argc==5) {
        // A skin may open modal script dialogs. Keep every test window off the user's desktop.
        auto desktopName=L"Vesper-refresh-"+animelogon::RandomHex(8);
        HDESK desktop=CreateDesktopW(desktopName.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
        if (!desktop) return 13;
        STARTUPINFOW startup{sizeof(startup)};
        startup.lpDesktop=desktopName.data();
        PROCESS_INFORMATION child{};
        std::wstring command=std::wstring(GetCommandLineW())+L" --private-desktop";
        wchar_t program[MAX_PATH]{};
        DWORD result=13;
        if (GetModuleFileNameW(nullptr,program,MAX_PATH) &&
            CreateProcessW(program,command.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&startup,&child)) {
            CloseHandle(child.hThread);
            WaitForSingleObject(child.hProcess,INFINITE);
            GetExitCodeProcess(child.hProcess,&result);
            CloseHandle(child.hProcess);
        }
        CloseDesktop(desktop);
        return result;
    }
    if(argc!=6 || std::wstring(argv[5])!=L"--private-desktop") return 2;
    namespace fs=std::filesystem;
    const auto work=fs::absolute(argv[2]);
    fs::create_directories(work);
    animelogon::paths::UseSandbox(work.wstring());
    animelogon::log::Open((work/L"host.log").wstring());
    const auto scan=rainmeter::Read(argv[1],(work/L"scan").wstring(),{},true);
    if(!scan.error.empty()){std::cout<<animelogon::ToUtf8(scan.error)<<'\n';return 3;}
    const std::wstring suffix=argv[3];
    const auto selected=std::find_if(scan.originals.begin(),scan.originals.end(),[&](const auto &skin){
        return skin.source.size()>=suffix.size() && skin.source.compare(skin.source.size()-suffix.size(),suffix.size(),suffix)==0;
    });
    if(selected==scan.originals.end())return 4;
    rainmeter::PreparedSkin prepared;std::wstring error;
    if(!rainmeter::PrepareSkin(argv[4],selected->file,selected->root,(work/L"session").wstring(),&prepared,&error)) {
        std::cout<<animelogon::ToUtf8(error)<<'\n';return 5;
    }
    rainmeter::Runtime runtime;
    if(!runtime.Start(prepared.engine,prepared.settings,&error))return 6;
    if(!runtime.Command(L"[!ActivateConfig \""+prepared.config+L"\" \""+prepared.variant+L"\"]"))return 7;
    const auto began=GetTickCount64();ULONGLONG refreshAt=began+2000;
    unsigned visibleFrames=0,refreshes=0;
    rainmeter::Frame lastFrame;
    while(GetTickCount64()-began<30000) {
        if(runtime.HasScriptErrorDialog()) {std::cout<<"FAIL: private skin opened a Windows Script Host dialog\n";return 12;}
        if(!runtime.Running()) {std::cout<<"FAIL: engine exit=0x"<<std::hex<<runtime.ExitCode()<<'\n';return 8;}
        if(GetTickCount64()>=refreshAt) {
            if(!runtime.Command(L"[!Refresh \""+prepared.config+L"\"]"))return 9;
            ++refreshes;refreshAt=GetTickCount64()+2000;
        }
        rainmeter::Frame frame;
        if(runtime.ReadFrame(runtime.SkinWindow(prepared.config,prepared.variant),&frame) && frame.opacity) {
            for(size_t pixel=0;pixel<frame.bgra.size();pixel+=4)
                if(frame.bgra[pixel+3] && (frame.bgra[pixel]||frame.bgra[pixel+1]||frame.bgra[pixel+2])) {++visibleFrames;break;}
            lastFrame=std::move(frame);
        }
        Sleep(50);
    }
    std::cout<<"visible frame reads="<<visibleFrames<<" refreshes="<<refreshes<<'\n';
    if(visibleFrames<20 || refreshes<10)return 10;
    const auto pixels=animelogon::bitmap::Build(lastFrame.width,lastFrame.height,lastFrame.bgra.data(),lastFrame.bgra.size());
    std::ofstream output(work/L"final.bmp",std::ios::binary);
    output.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
    if(!output)return 11;
    std::cout<<"PASS: original skin survived 30 seconds and repeated refreshes; external data correctness is a separate check\n";
    return 0;
}
