#include "rainmeterlive.h"
#include "animelogon/paths.h"
#include "animelogon/text.h"
#include "animelogon/log.h"
#include <tlhelp32.h>
#include <filesystem>
#include <iostream>

// Uses a persisted original skin. Only kills the private child of this test process.
int wmain(int argc,wchar_t **argv) {
    const bool gradient=argc==4 && std::wstring(argv[3])==L"--gradient";
    const bool properties=argc==4 && std::wstring(argv[3])==L"--properties";
    const bool expectDiagnostic=argc==4 && std::wstring(argv[3])==L"--expect-diagnostic";
    const bool hang=argc==4 && std::wstring(argv[3])==L"--hang";
    const bool sample=argc==4 && std::wstring(argv[3])==L"--sample";
    if (argc!=3 && argc!=5 && !expectDiagnostic && !properties && !gradient && !hang && !sample) return 2;
    animelogon::paths::UseSandbox(argv[1]);
    animelogon::log::Open((std::filesystem::path(argv[1])/L"recovery.log").wstring());
    const auto entries=app::RainmeterEntries(argv[2]);
    if (entries.empty() && !sample) return 3;
    app::RainmeterLive live;live.SetEntries(entries.empty()?entries:std::vector<app::RainmeterEntry>{entries.front()});
    if (sample) {
        unsigned frames=0;
        const auto began=GetTickCount64();
        while (GetTickCount64()-began<30000) {
            rainmeter::Frame frame;
            if (!entries.empty() && live.Read(entries.front().id,&frame,nullptr)) ++frames;
            Sleep(100);
        }
        live.SetEntries({});
        Sleep(3000);
        std::cout<<"entries="<<entries.size()<<" frame reads="<<frames<<"\n";
        return entries.empty() || frames?0:16;
    }
    const auto waitFrame=[&] {
        const auto began=GetTickCount64();
        std::wstring lastError;
        while (GetTickCount64()-began<15000) {
            rainmeter::Frame frame;std::wstring error,diagnostic;
            if (live.Read(entries.front().id,&frame,&error,&diagnostic) && !frame.bgra.empty()) {
                if (expectDiagnostic && diagnostic.empty()) {Sleep(50);continue;}
                if (expectDiagnostic) std::cout<<"diagnostic="<<animelogon::ToUtf8(diagnostic)<<'\n';
                if (argc==5 && (frame.width!=wcstoul(argv[3],nullptr,10) || frame.height!=wcstoul(argv[4],nullptr,10))) {
                    std::cout<<"wrong window="<<frame.width<<'x'<<frame.height<<'\n';
                } else return true;
            }
            lastError=error;
            Sleep(50);
        }
        std::cout<<"render error="<<animelogon::ToUtf8(lastError)<<'\n';
        return false;
    };
    if (!waitFrame()) return 4;
    if (gradient) {
        const auto began=GetTickCount64();
        while (GetTickCount64()-began<15000) {
            rainmeter::Frame frame;std::wstring error;
            if (live.Read(entries.front().id,&frame,&error)) {
                size_t red=0,blue=0,translucent=0;
                for (size_t pixel=0;pixel<frame.bgra.size();pixel+=4) {
                    const auto b=frame.bgra[pixel],g=frame.bgra[pixel+1],r=frame.bgra[pixel+2],a=frame.bgra[pixel+3];
                    if (r>40 && r>b*2 && g<10) ++red;
                    if (b>40 && b>r*2 && g<10) ++blue;
                    if (a>5 && a<250 && (b>40 || r>40)) ++translucent;
                }
                if (red>20 && blue>20 && translucent>20) {
                    std::cout<<"PASS: native gradient red="<<red<<" blue="<<blue<<" translucent="<<translucent<<'\n';return 0;
                }
            }
            Sleep(100);
        }
        std::cout<<"FAIL: native gradient/alpha missing\n";return 12;
    }
    if (properties) {
        const auto &entry=entries.front();
        if (!app::SetRainmeterProperty(entry,L"HighlightTextColor4",L"255,0,0,255")) return 10;
        live.SetEntries(app::RainmeterEntries(argv[2]));
        const auto began=GetTickCount64();
        while (GetTickCount64()-began<15000) {
            rainmeter::Frame frame;std::wstring error;
            if (live.Read(entry.id,&frame,&error)) {
                size_t red=0;
                for (size_t pixel=0;pixel<frame.bgra.size();pixel+=4)
                    if (frame.bgra[pixel]<10 && frame.bgra[pixel+1]<10 && frame.bgra[pixel+2]>240 && frame.bgra[pixel+3]>240) ++red;
                if (red>100) {std::cout<<"PASS: property changed native rendered pixels; red="<<red<<'\n';return 0;}
            }
            Sleep(50);
        }
        std::cout<<"FAIL: property did not reach native frame\n";return 11;
    }
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W process{sizeof(process)};DWORD child=0;
    if (Process32FirstW(snapshot,&process)) do {
        if (process.th32ParentProcessID==GetCurrentProcessId() && !_wcsicmp(process.szExeFile,L"Rainmeter.exe")) child=process.th32ProcessID;
    } while (Process32NextW(snapshot,&process));
    CloseHandle(snapshot);
    if (!child) return 5;
    if (hang) {
        struct Control { DWORD child, thread; } control{child,0};
        EnumWindows([](HWND window,LPARAM arg)->BOOL {
            auto &control=*reinterpret_cast<Control *>(arg);
            DWORD owner=0;
            const DWORD thread=GetWindowThreadProcessId(window,&owner);
            wchar_t name[64]{};
            if (owner!=control.child || !GetClassNameW(window,name,64) || wcscmp(name,L"DummyRainWClass")) return TRUE;
            control.thread=thread;
            return FALSE;
        },reinterpret_cast<LPARAM>(&control));
        HANDLE thread=OpenThread(THREAD_SUSPEND_RESUME|THREAD_QUERY_LIMITED_INFORMATION,FALSE,control.thread);
        if (!thread) return 13;
        const bool suspended=GetProcessIdOfThread(thread)==child && SuspendThread(thread)!=DWORD(-1);
        CloseHandle(thread);
        if (!suspended) return 13;
        const auto began=GetTickCount64();
        while (GetTickCount64()-began<10000) {
            std::wstring error;
            if (!live.Read(entries.front().id,nullptr,&error) && error.find(L"stopped responding")!=error.npos) {
                if (!waitFrame()) return 14;
                std::cout<<"PASS: private UI thread hung, stale frame cleared and replacement rendered\n";
                return 0;
            }
            Sleep(25);
        }
        return 15;
    }
    HANDLE modules=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,child);
    MODULEENTRY32W module{sizeof(module)};
    if (Module32FirstW(modules,&module)) do {
        std::cout<<"loaded="<<animelogon::ToUtf8(module.szExePath)<<'\n';
    } while (Module32NextW(modules,&module));
    CloseHandle(modules);
    HANDLE target=OpenProcess(PROCESS_TERMINATE|SYNCHRONIZE,FALSE,child);
    if (!target) return 6;
    const bool killed=TerminateProcess(target,123)!=FALSE;
    WaitForSingleObject(target,2000);CloseHandle(target);
    if (!killed) return 7;
    // Wait until the manager has observed the dead child; stale pixels must not count.
    Sleep(500);
    if (!waitFrame()) { std::cout<<"FAIL: private engine did not recover after forced exit\n";return 8; }
    std::cout<<"PASS: parent survived; original skin resumed after forced child exit\n";
    return 0;
}
