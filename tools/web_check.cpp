#include <windows.h>
#include <fstream>
#include <filesystem>
#include <cstdio>
#include <algorithm>
#include <chrono>
#include "animelogon/scenehost.h"
#include "animelogon/text.h"
#include "animelogon/paths.h"
using namespace animelogon;
int Run(const std::wstring &directory=L"",bool compatibility=false) {
    const std::string xml="<scene format=\"1\" name=\"Web renderer check\"><base web=\"web/index.html\"/><asset src=\"web/index.html\"/><asset src=\"web/project.json\"/></scene>";
    const std::string html="<!doctype html><body style='margin:0;overflow:hidden'><canvas id='c' width='800' height='600'></canvas><script>const gl=c.getContext('webgl2');function draw(t){if(gl){gl.clearColor((t%10000)/10000,.3,.8,1);gl.clear(gl.COLOR_BUFFER_BIT)}requestAnimationFrame(draw)}requestAnimationFrame(draw)</script>";
    const std::string project="{\"type\":\"web\",\"file\":\"index.html\"}";
    scene::Files files;
    for(const auto &[name,text]:std::vector<std::pair<std::wstring,std::string>>{{L"scene.xml",xml},{L"web/index.html",html},{L"web/project.json",project}})
        files.push_back({name,{text.begin(),text.end()}});
    if (compatibility) {
        const std::string page=R"HTML(<!doctype html><body style="margin:0;background:red"><script>
        (async()=>{
          try {
            if(screen.width!==innerWidth||screen.height!==innerHeight)throw Error('screen');
            const tests=[['bytes=1-3',206,'bcd'],['bytes=-2',206,'ef'],['bytes=9-',416,'']];
            for(const [range,code,text] of tests){
              const response=await fetch('space%20%23%20file.txt?test=1',{headers:{Range:range}});
              if(response.status!==code||await response.text()!==text)throw Error('range');
            }
            document.body.style.background='rgb(0,255,0)';
          }catch(e){document.body.textContent=e.message;}
        })();
        </script>)HTML";
        files[1].bytes.assign(page.begin(),page.end());
        const std::string content="abcdef";
        files.push_back({L"web/space # file.txt",{content.begin(),content.end()}});
        const auto manifest=xml.substr(0,xml.size()-8)+"<asset src=\"web/space # file.txt\"/></scene>";
        files[0].bytes.assign(manifest.begin(),manifest.end());
    }
    Microsoft::WRL::ComPtr<ID3D11Device> device;scene::Host host;std::wstring why;
    scene::Document document;
    if(!directory.empty()&&!scene::LoadFiles(directory,false,&files,&document,&why)){std::fwprintf(stderr,L"files: %s\n",why.c_str());return 1;}
    if(!scene::Device(&device,&why)||!host.Start(device.Get(),files,directory.empty()?800:1920,directory.empty()?600:1080,true,&why)){std::fwprintf(stderr,L"start: %s\n",why.c_str());return 1;}
    const auto until=GetTickCount64()+30000;
    while(!host.Ready()&&GetTickCount64()<until){host.Poll();if(host.Failed(&why)){std::fwprintf(stderr,L"render: %s\n",why.c_str());return 1;}Sleep(10);}
    if(!host.Ready()){std::puts("FAIL: first web frame timed out");return 1;}
    const auto first=host.Bitmap(&why);scene::Files normalized;
    if (compatibility) {
        const auto deadline=GetTickCount64()+5000;
        while(GetTickCount64()<deadline){
            host.SetRunning(true,{});
            host.Poll();
            const auto frame=host.Bitmap(&why);
            const size_t at=54+(300*800+400)*4;
            if(frame.size()>at+3&&frame[at]==0&&frame[at+1]==255&&frame[at+2]==0){
                std::puts("PASS: viewport screen dimensions, encoded local assets and byte-range responses");return 0;
            }
            if(host.Failed(&why))break;
            Sleep(20);
        }
        std::puts("FAIL: web compatibility fixture remained red");return 1;
    }
    if(!host.Normalized(&normalized,&why)||normalized.size()!=files.size()){std::puts("FAIL: normalized bundle");return 1;}
    host.SetRunning(false,{});Sleep(1000);host.Poll();
    const int duration=directory.empty()?1500:10000;
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if(!timer){std::puts("FAIL: high resolution polling timer unavailable");return 1;}
    scene::Inputs in;host.SetRunning(true,in,120);const auto wait=GetTickCount64()+duration;
    const int captured=host.CaptureFrames();
    std::vector<double> gaps;auto last=std::chrono::steady_clock::now();
    int frames=0;while(GetTickCount64()<wait){if(host.Poll()){++frames;const auto now=std::chrono::steady_clock::now();gaps.push_back(std::chrono::duration<double,std::milli>(now-last).count());last=now;}if(host.Failed(&why)){std::fwprintf(stderr,L"live: %s\n",why.c_str());CloseHandle(timer);return 1;}LARGE_INTEGER due{};due.QuadPart=-10000;SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE);WaitForSingleObject(timer,100);}
    CloseHandle(timer);
    host.Poll();const auto second=host.Bitmap(&why);
    const auto out=std::filesystem::path(paths::ModuleDir())/L"web-check";std::filesystem::create_directories(out);
    for(const auto &[name,bytes]:std::vector<std::pair<std::wstring,std::vector<uint8_t>>>{{L"first.bmp",first},{L"second.bmp",second}}){std::ofstream f(out/name,std::ios::binary);f.write((const char *)bytes.data(),bytes.size());}
    std::printf("Capture arrivals %.1f fps, browser %.1f fps\n",(host.CaptureFrames()-captured)*1000.0/duration,host.RenderFps());
    std::sort(gaps.begin(),gaps.end());if(!gaps.empty())std::printf("Received frame gaps: p95 %.1f ms, max %.1f ms\n",gaps[(gaps.size()-1)*95/100],gaps.back());
    if(first.empty()||first==second||(!directory.empty()&&frames*1000.0/duration<90)){std::printf("FAIL: WebGL animation did not resume or reach 90 fps (%d received frames)\n",frames);return 1;}
    std::printf("PASS: isolated web renderer, normalized bundle, changing GPU frames (%zu bytes), %.1f fps, last capture %.1f ms, browser %.1f fps\n",second.size(),frames*1000.0/duration,host.Milliseconds(),host.RenderFps());return 0;
}
SERVICE_STATUS_HANDLE serviceHandle;
bool consoleSession=false;
std::wstring checkDirectory;
int ConsoleCheck() {
    HANDLE own=nullptr,token=nullptr;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_ALL_ACCESS,&own))return 10;
    const bool copied=DuplicateTokenEx(own,TOKEN_ALL_ACCESS,nullptr,SecurityImpersonation,TokenPrimary,&token)!=FALSE;CloseHandle(own);
    if(!copied)return 11;
    DWORD session=WTSGetActiveConsoleSessionId();
    bool ok=session!=0xFFFFFFFF&&SetTokenInformation(token,TokenSessionId,&session,sizeof(session));
    const auto exe=paths::ModuleDir()+L"\\web_check.exe";auto cmd=L"\""+exe+L"\" --console";
    if(!checkDirectory.empty())cmd+=L" \""+checkDirectory+L"\"";
    STARTUPINFOW si{sizeof(si)};si.lpDesktop=const_cast<LPWSTR>(L"WinSta0\\Winlogon");PROCESS_INFORMATION pi{};
    ok=ok&&CreateProcessAsUserW(token,exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);CloseHandle(token);
    if(!ok)return 12;
    CloseHandle(pi.hThread);DWORD result=13;
    if(WaitForSingleObject(pi.hProcess,45000)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&result);else TerminateProcess(pi.hProcess,13);
    CloseHandle(pi.hProcess);return (int)result;
}
void WINAPI Control(DWORD){}
void WINAPI ServiceMain(DWORD,LPWSTR*) {
    serviceHandle=RegisterServiceCtrlHandlerW(L"VesperWebCheck",Control);SERVICE_STATUS status{SERVICE_WIN32_OWN_PROCESS,SERVICE_RUNNING,0,0,0,0,0};SetServiceStatus(serviceHandle,&status);
    FILE *file=nullptr;const auto log=std::filesystem::path(paths::ModuleDir())/L"web-check-service-error.txt";_wfreopen_s(&file,log.c_str(),L"w",stderr);
    _wfreopen_s(&file,(std::filesystem::path(paths::ModuleDir())/L"web-check-service-output.txt").c_str(),L"w",stdout);
    const int result=consoleSession?ConsoleCheck():Run();std::ofstream(std::filesystem::path(paths::ModuleDir())/L"web-check-service.txt")<<result;
    status.dwCurrentState=SERVICE_STOPPED;status.dwWin32ExitCode=result?ERROR_SERVICE_SPECIFIC_ERROR:0;status.dwServiceSpecificExitCode=result;SetServiceStatus(serviceHandle,&status);
}
int wmain(int argc,wchar_t **argv) {
    if(argc==2&&!wcscmp(argv[1],L"--compatibility"))return Run(L"",true);
    if(argc>=2&&(!wcscmp(argv[1],L"--service")||!wcscmp(argv[1],L"--service-console"))){consoleSession=!wcscmp(argv[1],L"--service-console");if(argc>2)checkDirectory=argv[2];SERVICE_TABLE_ENTRYW table[]={{const_cast<LPWSTR>(L"VesperWebCheck"),ServiceMain},{nullptr,nullptr}};return StartServiceCtrlDispatcherW(table)?0:1;}
    if(argc>=2&&!wcscmp(argv[1],L"--console")){FILE *file=nullptr;const auto log=std::filesystem::path(paths::ModuleDir())/L"web-check-console-error.txt";_wfreopen_s(&file,log.c_str(),L"w",stderr);_wfreopen_s(&file,(std::filesystem::path(paths::ModuleDir())/L"web-check-console-output.txt").c_str(),L"w",stdout);return Run(argc>2?argv[2]:L"");}
    return Run(argc>1?argv[1]:L"");
}
