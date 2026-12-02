// Runs an original skin in a private Rainmeter instance and verifies bridge output.
#include "rainmeterruntime.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <tlhelp32.h>
#include "animelogon/text.h"

bool SaveFrame(const rainmeter::Frame &frame, const std::filesystem::path &file) {
    BITMAPINFOHEADER info{sizeof(BITMAPINFOHEADER), static_cast<LONG>(frame.width), -static_cast<LONG>(frame.height), 1, 32, BI_RGB};
    BITMAPFILEHEADER header{0x4d42, static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(info) + frame.bgra.size()), 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(info)};
    std::ofstream output(file, std::ios::binary);
    output.write(reinterpret_cast<const char *>(&header), sizeof(header));
    output.write(reinterpret_cast<const char *>(&info), sizeof(info));
    output.write(reinterpret_cast<const char *>(frame.bgra.data()), frame.bgra.size());
    return output.good();
}
int wmain(int argc, wchar_t **argv) {

    if (argc != 6 && argc != 7) {
        std::wcerr << L"Usage: rainmeter_probe Rainmeter.exe settings.ini config variant.ini output-directory\n";
        return 2;
    }
    int samples=4;
    if (argc==7 && std::wstring(argv[6]).rfind(L"--samples=",0)==0) {
        wchar_t *end=nullptr;
        const auto parsed=wcstol(argv[6]+10,&end,10);
        if (!end || *end || parsed<4 || parsed>60) return 2;
        samples=(int)parsed;
    }
    rainmeter::Runtime runtime;
    std::wstring error;
    if (!runtime.Start(argv[1], argv[2], &error)) { std::wcerr << error << L'\n'; return 1; }
    if (!runtime.Command(L"[!ActivateConfig \"" + std::wstring(argv[3]) + L"\" \"" + argv[4] + L"\"]")) return 3;
    if (!runtime.Command(L"[!ZPos 0 \"" + std::wstring(argv[3]) + L"\"]")) return 3;
    std::filesystem::create_directories(argv[5]);
    size_t count = 0;
    for (int frame = 0; frame < samples; ++frame) {
        Sleep(1100);
        const auto windows = runtime.Windows();
        if (argc==7 && std::wstring(argv[6])==L"--selected" && !windows.empty()) {
            wchar_t caption[32768]{};GetWindowTextW(runtime.SkinWindow(argv[3],argv[4]),caption,32768);
            const auto suffix=L"\\"+std::wstring(argv[3])+L"\\"+argv[4];
            const std::wstring title=caption;
            if (title.size()<suffix.size() || _wcsicmp(title.c_str()+title.size()-suffix.size(),suffix.c_str())) {
                std::cout<<"FAIL: selected window is "<<animelogon::ToUtf8(title)<<'\n';return 11;
            }
        }
        std::wcout << L"Frame " << frame << L": " << windows.size() << L" skin windows\n";
        for (size_t index = 0; index < windows.size(); ++index) {
            if (argc==7 && std::wstring(argv[6])==L"--legacy-hide") ShowWindow(windows[index],SW_HIDE);
            wchar_t caption[1024]{};GetWindowTextW(windows[index],caption,1024);
            std::cout<<"window="<<animelogon::ToUtf8(caption)<<'\n';
            const auto file = std::filesystem::path(argv[5]) / (std::to_wstring(frame) + L"-" + std::to_wstring(index) + L".bmp");
            rainmeter::Frame pixels;
            bool ready = false;
            for (int retry = 0; retry < 40 && !ready; ++retry) {
                ready = runtime.ReadFrame(windows[index], &pixels);
                if (!ready) Sleep(25);
            }
            if (!ready || !SaveFrame(pixels, file)) return 4;
            std::cout << "Sequence " << pixels.sequence << " opacity="<<pixels.opacity<<"\n";
            if (frame==3 && !pixels.opacity) return 12;
            ++count;
        }
    }
    // Enumerate actual loaded modules, not just files copied beside the executable.
    HANDLE processes=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W process{sizeof(process)};
    if (Process32FirstW(processes,&process)) do {
        if (process.th32ParentProcessID!=GetCurrentProcessId() || _wcsicmp(process.szExeFile,L"Rainmeter.exe")) continue;
        HANDLE modules=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,process.th32ProcessID);
        MODULEENTRY32W module{sizeof(module)};
        if (Module32FirstW(modules,&module)) do {
            const std::wstring path=module.szExePath;
            if (path.find(L"\\engine\\")!=path.npos) std::cout<<"loaded="<<animelogon::ToUtf8(path)<<'\n';
        } while (Module32NextW(modules,&module));
        CloseHandle(modules);
    } while (Process32NextW(processes,&process));
    CloseHandle(processes);
    runtime.Stop();
    if (runtime.Running()) return 5;
    return count ? 0 : 6;
}
