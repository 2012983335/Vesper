// Web content runs in WebView2's sandbox, hosted by a restricted user/LocalService process.
// Only packaged resources are served; the SYSTEM overlay receives completed GPU textures.
#include <windows.h>
#include <d3d11_1.h>
#include <d3d10.h>
#include <dxgi1_2.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <sddl.h>
#include <wrl.h>
#include <roapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <tlhelp32.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <chrono>
#include <atomic>
#include <thread>
#include <memory>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <map>
#include <vector>
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#include "protocol.h"
#include "json.h"
#include "animelogon/image.h"
#include "animelogon/i18n.h"
#include "animelogon/paths.h"
#include "animelogon/scene.h"
#include "animelogon/scenehost.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
using namespace Microsoft::WRL;
using namespace animelogon;
namespace capture=winrt::Windows::Graphics::Capture;
namespace directx=winrt::Windows::Graphics::DirectX;
namespace {
constexpr wchar_t kOrigin[]=L"https://wallpaper.vesper.invalid/";
std::wstring Lower(std::wstring s) { for(auto &c:s)c=(wchar_t)towlower(c);return s; }
std::wstring Mime(const std::wstring &name) {
    const auto dot=name.find_last_of(L'.');const auto ext=Lower(name.substr(dot==std::wstring::npos?name.size():dot));
    static const std::map<std::wstring,std::wstring> types{{L".html",L"text/html; charset=utf-8"},{L".htm",L"text/html; charset=utf-8"},
        {L".js",L"text/javascript; charset=utf-8"},{L".mjs",L"text/javascript; charset=utf-8"},{L".css",L"text/css; charset=utf-8"},
        {L".json",L"application/json"},{L".png",L"image/png"},{L".jpg",L"image/jpeg"},{L".jpeg",L"image/jpeg"},{L".svg",L"image/svg+xml"},
        {L".gif",L"image/gif"},{L".webp",L"image/webp"},{L".mp4",L"video/mp4"},{L".webm",L"video/webm"},{L".ogg",L"audio/ogg"},
        {L".mp3",L"audio/mpeg"},{L".wav",L"audio/wav"},{L".woff",L"font/woff"},{L".woff2",L"font/woff2"},{L".ttf",L"font/ttf"},
        {L".otf",L"font/otf"},{L".wasm",L"application/wasm"}};
    const auto it=types.find(ext);return it==types.end()?L"application/octet-stream":it->second;
}
std::wstring Url(const std::wstring &entry) {
    std::wstring out=kOrigin;constexpr wchar_t hex[]=L"0123456789ABCDEF";
    for(unsigned char c:ToUtf8(entry.substr(4))) {
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='.'||c=='_'||c=='-')out+=(wchar_t)c;
        else {out+=L'%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
std::wstring RunningWallpaperEngine() {
    DWORD session=0;ProcessIdToSessionId(GetCurrentProcessId(),&session);
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE)return L"";
    PROCESSENTRY32W entry{sizeof(entry)};std::wstring result;
    for(BOOL next=Process32FirstW(snapshot,&entry);next;next=Process32NextW(snapshot,&entry)) {
        if(_wcsicmp(entry.szExeFile,L"wallpaper64.exe")&&_wcsicmp(entry.szExeFile,L"wallpaper32.exe"))continue;
        DWORD owner=0;if(!ProcessIdToSessionId(entry.th32ProcessID,&owner)||owner!=session)continue;
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);if(!process)continue;
        std::vector<wchar_t> path(32768);DWORD size=(DWORD)path.size();
        if(QueryFullProcessImageNameW(process,0,path.data(),&size))result.assign(path.data(),size);
        CloseHandle(process);if(!result.empty())break;
    }
    CloseHandle(snapshot);return result;
}
bool ControlWallpaper(const std::wstring &exe,const std::wstring &command,const std::wstring &location,
                      const std::wstring &project,int width,int height,bool background=false) {
    // Never let a missing target turn a Vesper cleanup into a global desktop command.
    if(location.empty())return false;
    std::wstring args=L"\""+exe+L"\" -control "+command;
    if(command==L"openWallpaper")args+=L" -file \""+project+L"\" -playInWindow \""+location+L"\" -width "+std::to_wstring(width)+L" -height "+std::to_wstring(height)+L" -borderless";
    else if(command==L"applyProperties") {
        // Wallpaper Engine parses the RAW delimiters directly from the command line.
        args+=L" -location \""+location+L"\" -properties "+project;
    }
    else args+=L" -location \""+location+L"\"";
    // WGC needs a monitor intersection; keep only a border pixel at the desktop edge.
    if(command==L"openWallpaper" && background)
        args+=L" -x "+std::to_wstring(GetSystemMetrics(SM_CXSCREEN)-1)+L" -y "+std::to_wstring(GetSystemMetrics(SM_CYSCREEN)-1);
    STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION process{};
    const auto slash=exe.find_last_of(L"\\/");const std::wstring cwd=slash==std::wstring::npos?L"":exe.substr(0,slash);
    if(!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,cwd.empty()?nullptr:cwd.c_str(),&startup,&process))return false;
    CloseHandle(process.hThread);const DWORD wait=WaitForSingleObject(process.hProcess,command==L"closeWallpaper"?1000:10000);DWORD code=1;
    if(wait==WAIT_OBJECT_0)GetExitCodeProcess(process.hProcess,&code);
    else TerminateProcess(process.hProcess,1);
    CloseHandle(process.hProcess);return wait==WAIT_OBJECT_0&&code==0;
}
bool WriteEngineFile(const std::wstring &path,const std::vector<uint8_t> &bytes) {
    const auto slash=path.find_last_of(L'\\');
    if(slash==std::wstring::npos||!paths::CreateDirectories(path.substr(0,slash)))return false;
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    bool ok=true;for(size_t at=0;ok&&at<bytes.size();) {DWORD want=(DWORD)std::min<size_t>(bytes.size()-at,1u<<24),done=0;ok=WriteFile(file,bytes.data()+at,want,&done,nullptr)&&done==want;at+=done;}
    CloseHandle(file);return ok;
}
std::wstring Bridge(const scene::Files &files, bool configuring = false, UINT width = 0, UINT height = 0) {
    json::Writer properties;properties.BeginObject();
    const auto *projectFile=scene::Find(files,L"web/project.json");
    if(!projectFile)projectFile=scene::Find(files,L"engine/project.json");
    if(const auto *file=projectFile) {
        json::Value project;
        std::string_view text((const char *)file->bytes.data(),file->bytes.size());if(text.size()>=3&&text.substr(0,3)=="\xEF\xBB\xBF")text.remove_prefix(3);
        if(json::Parse(FromUtf8(text),&project))
            for(const auto &[key,property]:project[L"general"][L"properties"].Members()) {
                const auto &value=property[L"value"];
                if(!value.IsBool()&&!value.IsNumber()&&!value.IsString())continue;
                properties.Key(key).BeginObject().Key(L"value");
                if(value.IsBool())properties.Bool(value.Bool());else if(value.IsNumber())properties.Number(value.Num());else properties.String(value.Str());
                properties.Member(L"type",property[L"type"].Str()).Member(L"text",property[L"text"].Str(key));
                properties.Key(L"options").Write(property[L"options"]);
                if(property[L"min"].IsNumber())properties.Key(L"min").Write(property[L"min"]);
                if(property[L"max"].IsNumber())properties.Key(L"max").Write(property[L"max"]);
                properties.EndObject();
            }
    }
    properties.EndObject();
    json::Writer saved; saved.String(L"{}");
    const auto *state=scene::Find(files,L"web/vesper-settings.json");
    if(!state)state=scene::Find(files,L"engine/vesper-settings.json");
    if(state && state->bytes.size()<=1024*1024) saved=json::Writer(), saved.String(FromUtf8(std::string_view((const char*)state->bytes.data(),state->bytes.size())));
    std::wstring bootstrap=L"let state={};try{state=JSON.parse("+saved.text()+L")||{};}catch{};for(const [k,v] of Object.entries(state.storage||{})){try{localStorage.setItem(k,v);}catch{}};";
    if (!configuring && width && height) {
        bootstrap+=L"for(const [key,value] of Object.entries({width:"+std::to_wstring(width)+L",availWidth:"+
            std::to_wstring(width)+L",height:"+std::to_wstring(height)+L",availHeight:"+std::to_wstring(height)+
            L"})){try{Object.defineProperty(screen,key,{configurable:true,get:()=>value});}catch{}};";
    }
    std::wstring script=LR"JS((()=>{'use strict';)JS"+bootstrap+L"const properties="+properties.text()+LR"JS(;
for(const [k,v] of Object.entries(state.properties||{})){if(properties[k])properties[k].value=v;}
window.__vesperProperties=properties;
let listener;Object.defineProperty(window,'wallpaperPropertyListener',{configurable:true,get:()=>listener,set:value=>{listener=value;queueMicrotask(()=>{try{value?.applyUserProperties?.(properties);value?.applyGeneralProperties?.({fps:120});}catch(e){console.error(e);}});}});
window.wallpaperRegisterAudioListener=callback=>{window.__animeAudio=callback;};
window.wallpaperRequestRandomFileForProperty=(_name,callback)=>callback?.('');
window.wallpaperRequestFileForProperty=(_name,callback)=>callback?.('');
window.wallpaperPluginListener={};
window.__animePause=paused=>{try{listener?.setPaused?.(paused);}catch{}};
let frames=0,started=performance.now();function rate(t){++frames;if(t-started>=1000){window.__animeFps=frames*1000/(t-started);frames=0;started=t;}requestAnimationFrame(rate);}requestAnimationFrame(rate);
})();)JS" + (configuring ? LR"JS(
addEventListener('DOMContentLoaded',()=>{
 const box=document.createElement('div');box.style.cssText='position:fixed;left:12px;top:12px;z-index:2147483647;background:#211c2c;color:white;padding:12px;border-radius:12px;max-height:85vh;overflow:auto;font:14px system-ui;box-shadow:0 8px 32px #0008';
 const save=document.createElement('button');save.textContent=__VESPER_SAVE__;save.onclick=()=>{const storage={};for(let i=0;i<localStorage.length;i++){let k=localStorage.key(i);storage[k]=localStorage.getItem(k);}const properties=Object.fromEntries(Object.entries(window.__vesperProperties||{}).map(([k,v])=>[k,v.value]));chrome.webview.postMessage(JSON.stringify({properties,storage}));};box.append(save);
 const details=document.createElement('details'),title=document.createElement('summary');title.textContent=__VESPER_PROPERTIES__;details.append(title);
 for(const [key,prop] of Object.entries(window.__vesperProperties||{})){
  const row=document.createElement('label');row.style.cssText='display:block;margin:10px 0';row.textContent=(prop.text||key)+' ';
  const input=document.createElement(Array.isArray(prop.options)?'select':'input');if(Array.isArray(prop.options)){for(const o of prop.options){const option=document.createElement('option');option.value=o.value;option.textContent=o.label||String(o.value);input.append(option);}}else input.type=typeof prop.value==='boolean'?'checkbox':typeof prop.value==='number'?'number':'text';
  if(input.type==='checkbox')input.checked=prop.value;else input.value=String(prop.value);if(input.type==='number'){input.step='any';if(prop.min!==undefined)input.min=prop.min;if(prop.max!==undefined)input.max=prop.max;}
  input.onchange=()=>{prop.value=input.type==='checkbox'?input.checked:typeof prop.value==='number'?Number(input.value):input.value;window.wallpaperPropertyListener?.applyUserProperties?.({[key]:prop});chrome.webview.postMessage(JSON.stringify({preview:{[key]:prop.value}}));};row.append(input);details.append(row);
 }
 box.append(details);document.body.append(box);chrome.webview.postMessage(JSON.stringify({preview:Object.fromEntries(Object.entries(window.__vesperProperties||{}).map(([k,v])=>[k,v.value]))}));
});
)JS" : L"");
    for (const auto &label : {std::pair{L"__VESPER_SAVE__", "ui.configure.save"},
                             std::pair{L"__VESPER_PROPERTIES__", "ui.configure.properties"}}) {
        json::Writer quoted;
        quoted.String(i18n::Tr(label.second));
        const size_t at = script.find(label.first);
        if (at != std::wstring::npos) script.replace(at, wcslen(label.first), quoted.text());
    }
    return script;
}
struct Browser {
    struct Wake {
        HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        std::atomic<LONG> frames{0};
        ~Wake(){if(event)CloseHandle(event);}
    };
    const scene::ipc::Command *command=nullptr;
    scene::ipc::Status *status=nullptr;
    scene::Files files;
    scene::Document document;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> output;
    ComPtr<IDXGIKeyedMutex> mutex;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    capture::Direct3D11CaptureFramePool framePool{nullptr};
    capture::GraphicsCaptureSession captureSession{nullptr};
    std::shared_ptr<Wake> captureWake;
    HANDLE captureStop=nullptr;
    std::thread captureThread;
    DWORD uiThread=GetCurrentThreadId();
    std::chrono::steady_clock::time_point nextFrame{};
    HWND window=nullptr;
    std::wstring profile;
    std::wstring engineExe,engineLocation;
    HWND controlWindow=nullptr;
    ULONGLONG navigated=0,inactiveAt=0,started=GetTickCount64();
    std::atomic<bool> first{true};
    bool visible=true,gpu=true,pending=false,engine=false,configuring=false;
    std::wstring configDir;
    ULONGLONG lastCapture=0,captureAfter=0;
    ULONGLONG lastStats=0;
    static LRESULT CALLBACK Proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
        if(msg==WM_NCCREATE)SetWindowLongPtrW(hwnd,GWLP_USERDATA,(LONG_PTR)((CREATESTRUCTW *)lp)->lpCreateParams);
        auto *self=(Browser *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
        if(self&&self->configuring&&msg==WM_DESTROY){PostQuitMessage(1);return 0;}
        if(self&&msg==WM_TIMER){self->Tick();return 0;}
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    void Fail(const std::wstring &why,HRESULT hr=E_FAIL) {
        const auto text=Format(L"%s (0x%08X)",why.c_str(),hr);
        wcsncpy_s(status->error,text.c_str(),_TRUNCATE);status->result=hr;InterlockedExchange(&status->state,-1);PostThreadMessageW(uiThread,WM_QUIT,1,0);
    }
    HRESULT Resource(ICoreWebView2WebResourceRequestedEventArgs *args) {
        ComPtr<ICoreWebView2WebResourceRequest> request;args->get_Request(&request);
        LPWSTR raw=nullptr;request->get_Uri(&raw);std::wstring uri=raw?raw:L"";CoTaskMemFree(raw);
        const scene::File *file=nullptr;std::wstring name;
        if(uri.compare(0,std::size(kOrigin)-1,kOrigin)==0) {
            name=uri.substr(std::size(kOrigin)-1);name.resize(name.find_first_of(L"?#")==std::wstring::npos?name.size():name.find_first_of(L"?#"));
            std::vector<wchar_t> decoded(name.begin(),name.end());decoded.push_back(0);
            if(SUCCEEDED(UrlUnescapeW(decoded.data(),nullptr,nullptr,URL_UNESCAPE_INPLACE|URL_UNESCAPE_AS_UTF8))) {
                name=L"web/"+std::wstring(decoded.data());
                if(scene::IsWebAssetName(name))for(const auto &candidate:files)if(EqualsNoCase(candidate.name,name)){file=&candidate;break;}
            }
        }
        ComPtr<IStream> body;
        size_t offset=0,length=file?file->bytes.size():0;
        int code=file?200:403;
        std::wstring rangeHeader;
        if (file) {
            ComPtr<ICoreWebView2HttpRequestHeaders> headers;
            request->get_Headers(&headers);
            LPWSTR rawRange=nullptr;
            if (headers && SUCCEEDED(headers->GetHeader(L"Range",&rawRange)) && rawRange) {
                const std::wstring range=rawRange;
                CoTaskMemFree(rawRange);
                const auto dash=range.find(L'-',6);
                const auto number=[](const std::wstring &text,long long *value) {
                    return !text.empty() && text.find_first_not_of(L"0123456789")==text.npos && ParseInt(text,value);
                };
                long long firstByte=0,lastByte=0;
                bool valid=range.rfind(L"bytes=",0)==0 && dash!=range.npos && length>0;
                if (valid && dash==6) {
                    valid=number(range.substr(7),&lastByte) && lastByte>0;
                    if (valid) offset=length-std::min<uint64_t>(length,lastByte);
                } else if (valid) {
                    valid=number(range.substr(6,dash-6),&firstByte) && uint64_t(firstByte)<length;
                    if (valid) {
                        offset=static_cast<size_t>(firstByte);
                        if (dash+1<range.size()) {
                            valid=number(range.substr(dash+1),&lastByte) && lastByte>=firstByte;
                            if (valid) length=std::min<uint64_t>(length,uint64_t(lastByte)+1);
                        }
                    }
                }
                if (valid) {
                    length-=offset;code=206;
                    rangeHeader=L"Content-Range: bytes "+std::to_wstring(offset)+L"-"+std::to_wstring(offset+length-1)+L"/"+std::to_wstring(file->bytes.size())+L"\r\n";
                } else {
                    length=0;code=416;
                    rangeHeader=L"Content-Range: bytes */"+std::to_wstring(file->bytes.size())+L"\r\n";
                }
            }
        }
        LPWSTR method=nullptr;request->get_Method(&method);
        const bool head=method && !wcscmp(method,L"HEAD");CoTaskMemFree(method);
        if(file&&length&&!head)body.Attach(SHCreateMemStream(file->bytes.data()+offset,(UINT)length));
        else CreateStreamOnHGlobal(nullptr,TRUE,&body);
        const auto headers=L"Content-Type: "+(file?Mime(file->name):L"text/plain")+L"\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"+
            (file?L"Accept-Ranges: bytes\r\nContent-Length: "+std::to_wstring(length)+L"\r\n":L"")+rangeHeader;
        ComPtr<ICoreWebView2WebResourceResponse> response;
        HRESULT hr=environment->CreateWebResourceResponse(body.Get(),code,code==206?L"Partial Content":code==416?L"Range Not Satisfiable":file?L"OK":L"Blocked resource",headers.c_str(),&response);
        return SUCCEEDED(hr)?args->put_Response(response.Get()):hr;
    }
    void Captured(IStream *stream,HRESULT hr,ULONGLONG at) {
        pending=false;
        if(FAILED(hr)){Fail(L"web frame capture failed",hr);return;}
        STATSTG stat{};LARGE_INTEGER zero{};std::wstring why;image::Picture picture;
        if(FAILED(stream->Stat(&stat,STATFLAG_NONAME))||stat.cbSize.QuadPart>128ull*1024*1024||FAILED(stream->Seek(zero,STREAM_SEEK_SET,nullptr))){Fail(L"invalid web frame stream");return;}
        std::vector<uint8_t> bytes((size_t)stat.cbSize.QuadPart);ULONG read=0;
        if(FAILED(stream->Read(bytes.data(),(ULONG)bytes.size(),&read))||read!=bytes.size()||
            image::NormalizeBytes(bytes.data(),bytes.size(),&picture,&why)!=image::Status::Ok||
            picture.width!=(int)command->width||picture.height!=(int)command->height){Fail(L"invalid web frame dimensions");return;}
        if(mutex->AcquireSync(0,0)==S_OK) {
            context->UpdateSubresource(output.Get(),0,nullptr,picture.bgra.data(),picture.width*4,0);context->Flush();
            status->sequence=command->sequence;status->milliseconds=(float)(GetTickCount64()-at);
            mutex->ReleaseSync(1);InterlockedIncrement(&status->frames);InterlockedExchange(&status->state,2);first=false;
        }
    }
    bool StartCapture() {
        const wchar_t *stage=L"factory";
        try {
            auto factory=winrt::get_activation_factory<capture::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
            stage=L"window item";
            capture::GraphicsCaptureItem item{nullptr};winrt::check_hresult(factory->CreateForWindow(window,winrt::guid_of<capture::GraphicsCaptureItem>(),winrt::put_abi(item)));
            const auto canvas=item.Size();
            if(canvas.Width<=0 || canvas.Height<=0)return false;
            stage=L"graphics device";
            ComPtr<IDXGIDevice> dxgi;winrt::check_hresult(device.As(&dxgi));
            winrt::com_ptr<::IInspectable> inspectable;winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),inspectable.put()));
            stage=L"frame pool";framePool=capture::Direct3D11CaptureFramePool::CreateFreeThreaded(inspectable.as<directx::Direct3D11::IDirect3DDevice>(),directx::DirectXPixelFormat::B8G8R8A8UIntNormalized,2,item.Size());
            stage=L"capture session";
            captureSession=framePool.CreateCaptureSession(item);captureSession.IsCursorCaptureEnabled(false);
            captureWake=std::make_shared<Wake>();captureStop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            winrt::check_bool(captureWake->event&&captureStop);
            const auto wake=captureWake;
            framePool.FrameArrived([wake](const auto &,const auto &){++wake->frames;SetEvent(wake->event);});
            captureThread=std::thread([this,wake]{
                const HRESULT com=RoInitialize(RO_INIT_MULTITHREADED);
                if(FAILED(com)){Fail(L"web GPU thread initialization failed",com);return;}
                const HANDLE events[]{captureStop,wake->event};
                const auto interval=std::chrono::nanoseconds(1000000000/120);
                try{while(WaitForMultipleObjects(2,events,FALSE,8)!=WAIT_OBJECT_0){
                    status->captureFrames=wake->frames.load();
                    if(!first&&!command->running&&!command->redraw){while(auto frame=framePool.TryGetNextFrame())frame.Close();continue;}
                    const auto at=std::chrono::steady_clock::now();if(at<nextFrame)continue;
                    // Preserve the cadence through small delays instead of dropping the next frame.
                    if(CaptureFrame()){nextFrame+=interval;if(nextFrame+interval*4<at)nextFrame=at;}
                }}catch(const winrt::hresult_error &e){Fail(L"web GPU frame pool failed",e.code());}
                if(SUCCEEDED(com))RoUninitialize();
            });
            captureSession.StartCapture();
            SetWindowPos(window,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
            ComPtr<ITaskbarList> taskbar;
            if(SUCCEEDED(CoCreateInstance(CLSID_TaskbarList,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&taskbar)))&&SUCCEEDED(taskbar->HrInit()))taskbar->DeleteTab(window);
            return true;
        }catch(const winrt::hresult_error &e){
            // The foreign HWND may exist before DWM has a capturable surface.
            if(first && !wcscmp(stage,L"window item") && IsWindow(window) &&
               e.code()==E_INVALIDARG && GetTickCount64()-started<20000) {
                captureAfter=GetTickCount64()+100;
                return false;
            }
            wchar_t station[128]{},desktop[128]{};DWORD size=0;
            GetUserObjectInformationW(GetProcessWindowStation(),UOI_NAME,station,sizeof(station),&size);
            GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof(desktop),&size);
            Fail(Format(L"web GPU capture: %s, hwnd=%llu visible=%d root=%llu %s/%s",stage,(unsigned long long)(uintptr_t)window,IsWindowVisible(window),(unsigned long long)(uintptr_t)GetAncestor(window,GA_ROOT),station,desktop),e.code());return false;
        }
    }
    bool CaptureFrame() {
        try {
            auto frame=framePool.TryGetNextFrame();if(!frame)return false;
            while(auto newer=framePool.TryGetNextFrame()){frame.Close();frame=std::move(newer);}
            ComPtr<ID3D11Texture2D> texture;
            winrt::check_hresult(frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()->GetInterface(IID_PPV_ARGS(&texture)));
            D3D11_TEXTURE2D_DESC desc{};texture->GetDesc(&desc);
            if(desc.Width<command->width||desc.Height<command->height){frame.Close();Fail(L"invalid web GPU frame dimensions");return false;}
            if(mutex->AcquireSync(0,0)!=S_OK){frame.Close();return false;}
            const auto at=std::chrono::steady_clock::now();
            const D3D11_BOX box{0,0,0,command->width,command->height,1};context->CopySubresourceRegion(output.Get(),0,0,0,0,texture.Get(),0,&box);context->Flush();
            frame.Close();
            status->sequence=command->sequence;status->milliseconds=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-at).count();
            mutex->ReleaseSync(1);InterlockedIncrement(&status->frames);InterlockedExchange(&status->state,2);first=false;
            return true;
        }catch(const winrt::hresult_error &e){Fail(L"web GPU frame capture failed",e.code());return false;}
    }
    void Tick() {
        if(configuring)return;
        if(command->stop){PostQuitMessage(0);return;}
        const auto now=GetTickCount64();
        if(engine) {
            if(first&&now-started>30000){Fail(L"Wallpaper Engine scene did not produce a frame within 30 seconds");return;}
            if(!framePool&&window&&IsWindow(window)&&now>=captureAfter)StartCapture();
            return;
        }
        if(first&&now-started>25000){Fail(L"web wallpaper did not produce a frame within 25 seconds");return;}
        if(!view||!navigated||now-navigated<2500)return;
        const bool active=first||command->running||command->redraw;
        if(active)inactiveAt=0;else if(!inactiveAt)inactiveAt=now;
        if(active!=visible&&(active||now-inactiveAt>=500)) {
            visible=active;controller->put_IsVisible(active);
            ComPtr<ICoreWebView2_3> v3;
            if(SUCCEEDED(view.As(&v3))) {
                if(active)v3->Resume();else v3->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>([this,v3](HRESULT,BOOL)->HRESULT{
                    // Resume can arrive while TrySuspend is still pending.
                    if(command->running||command->redraw){v3->Resume();controller->put_IsVisible(TRUE);visible=true;}
                    return S_OK;
                }).Get());
            }
            view->ExecuteScript(active?L"window.__animePause?.(false)":L"window.__animePause?.(true)",nullptr);
            if(active&&captureWake)SetEvent(captureWake->event);
        }
        if(!active)return;
        if(now-lastStats>=2000){lastStats=now;view->ExecuteScript(L"window.__animeFps||0",Callback<ICoreWebView2ExecuteScriptCompletedHandler>([this](HRESULT hr,LPCWSTR value)->HRESULT{if(SUCCEEDED(hr)&&value)status->renderFps=(float)wcstod(value,nullptr);return S_OK;}).Get());}
        if(!gpu) {
            if(pending||now-lastCapture<33)return;
            lastCapture=now;pending=true;
            ComPtr<IStream> stream;CreateStreamOnHGlobal(nullptr,TRUE,&stream);
            const HRESULT hr=view->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_JPEG,stream.Get(),
                Callback<ICoreWebView2CapturePreviewCompletedHandler>([this,stream,now](HRESULT hr)->HRESULT{Captured(stream.Get(),hr,now);return S_OK;}).Get());
            if(FAILED(hr)){pending=false;Fail(L"web frame capture could not start",hr);}return;
        }
        if(!framePool&&now>=captureAfter&&!StartCapture())return;
    }
    bool Open() {
        if(command->width>7680||command->height>4320){Fail(L"web wallpaper canvas exceeds 7680 x 4320");return false;}
        wchar_t temp[32768]{};if(!GetTempPathW((DWORD)std::size(temp),temp)){Fail(L"web cache path unavailable");return false;}
        profile=std::wstring(temp)+L"Vesper.Web."+RandomHex(12);
        HANDLE token=nullptr;DWORD count=0;OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token);GetTokenInformation(token,TokenUser,nullptr,0,&count);std::vector<BYTE> user(count);
        LPWSTR sid=nullptr;bool tokenOk=GetTokenInformation(token,TokenUser,user.data(),count,&count)&&ConvertSidToStringSidW(((TOKEN_USER *)user.data())->User.Sid,&sid);if(token)CloseHandle(token);
        if(!tokenOk){Fail(L"web renderer identity unavailable");return false;}
        const bool system=IsWellKnownSid(((TOKEN_USER *)user.data())->User.Sid,WinLocalSystemSid)!=FALSE;
        const auto access=L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;"+std::wstring(sid)+L")";LocalFree(sid);
        if(system){Fail(L"web renderer must not run as SYSTEM");return false;}
        PSECURITY_DESCRIPTOR sd=nullptr;ConvertStringSecurityDescriptorToSecurityDescriptorW(access.c_str(),SDDL_REVISION_1,&sd,nullptr);SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
        const BOOL made=CreateDirectoryW(profile.c_str(),&sa);if(sd)LocalFree(sd);if(!made){Fail(L"private web cache could not be created",HRESULT_FROM_WIN32(GetLastError()));return false;}
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        WNDCLASSW wc{};wc.lpfnWndProc=Proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"VesperWebRenderer";RegisterClassW(&wc);
        // A border pixel keeps GPU composition alive without placing the wallpaper over the desktop.
        const int x=!configuring&&command->backgroundPreview?GetSystemMetrics(SM_CXSCREEN)-1:0;
        const int y=!configuring&&command->backgroundPreview?GetSystemMetrics(SM_CYSCREEN)-1:0;
        window=CreateWindowExW(!configuring?WS_EX_APPWINDOW|WS_EX_NOACTIVATE:0,wc.lpszClassName,configuring?L"Vesper Wallpaper Settings":L"Vesper Wallpaper Renderer",configuring?WS_OVERLAPPEDWINDOW:WS_POPUP,x,y,command->width,command->height,nullptr,nullptr,wc.hInstance,this);
        if(!window){Fail(L"private web window could not be created");return false;}
        ShowWindow(window,configuring?SW_SHOW:SW_SHOWNOACTIVATE);UpdateWindow(window);SetTimer(window,1,16,nullptr);
        if(gpu&&!configuring)SetWindowPos(window,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        auto options=Make<CoreWebView2EnvironmentOptions>();
        options->put_AdditionalBrowserArguments(L"--disable-backgrounding-occluded-windows --disable-renderer-backgrounding --disable-background-timer-throttling --autoplay-policy=no-user-gesture-required");
        const HRESULT hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,profile.c_str(),options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT hr,ICoreWebView2Environment *env)->HRESULT{
                if(FAILED(hr)){Fail(L"WebView2 environment failed",hr);return S_OK;}environment=env;
                return env->CreateCoreWebView2Controller(window,Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([this](HRESULT hr,ICoreWebView2Controller *c)->HRESULT{
                    if(FAILED(hr)){Fail(L"WebView2 controller failed",hr);return S_OK;}controller=c;c->get_CoreWebView2(&view);
                    RECT bounds{0,0,(LONG)command->width,(LONG)command->height};c->put_Bounds(bounds);c->put_IsVisible(TRUE);
                    ComPtr<ICoreWebView2Controller3> c3;if(SUCCEEDED(controller.As(&c3))){c3->put_ShouldDetectMonitorScaleChanges(FALSE);c3->put_RasterizationScale(1);}
                    ComPtr<ICoreWebView2Settings> settings;view->get_Settings(&settings);settings->put_IsWebMessageEnabled(configuring?TRUE:FALSE);settings->put_AreDefaultScriptDialogsEnabled(FALSE);settings->put_AreDevToolsEnabled(FALSE);settings->put_AreDefaultContextMenusEnabled(FALSE);
                    ComPtr<ICoreWebView2_8> v8;if(SUCCEEDED(view.As(&v8)))v8->put_IsMuted(TRUE);
                    EventRegistrationToken event{};
                    view->AddWebResourceRequestedFilter(L"*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
                    view->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([this](ICoreWebView2*,ICoreWebView2WebResourceRequestedEventArgs *args)->HRESULT{return Resource(args);}).Get(),&event);
                    view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs *args)->HRESULT{LPWSTR uri=nullptr;args->get_Uri(&uri);if(!uri||wcsncmp(uri,kOrigin,std::size(kOrigin)-1))args->put_Cancel(TRUE);CoTaskMemFree(uri);return S_OK;}).Get(),&event);
                    view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs *args)->HRESULT{return args->put_Handled(TRUE);}).Get(),&event);
                    view->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([this](ICoreWebView2*,ICoreWebView2ProcessFailedEventArgs *args)->HRESULT{
                        COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                        if(SUCCEEDED(args->get_ProcessFailedKind(&kind)) &&
                           (kind==COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
                            kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED ||
                            kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE))
                            Fail(Format(L"web wallpaper browser failed (kind %d)",int(kind)));
                        return S_OK;
                    }).Get(),&event);
                    view->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>([](ICoreWebView2*,ICoreWebView2PermissionRequestedEventArgs *args)->HRESULT{return args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);}).Get(),&event);
                    ComPtr<ICoreWebView2_4> v4;if(SUCCEEDED(view.As(&v4)))v4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([](ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs *args)->HRESULT{return args->put_Cancel(TRUE);}).Get(),&event);
                    view->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([this](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs *args)->HRESULT{BOOL ok=FALSE;args->get_IsSuccess(&ok);if(ok)navigated=GetTickCount64();else Fail(L"web wallpaper navigation failed");return S_OK;}).Get(),&event);
                    if(configuring)view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>([this](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs *args)->HRESULT{
                        LPWSTR raw=nullptr;args->TryGetWebMessageAsString(&raw);json::Value checked;
                        const std::wstring text=raw?raw:L"";CoTaskMemFree(raw);
                        if(text.size()>512*1024||!json::Parse(text,&checked))return S_OK;
                        if(checked[L"preview"].IsObject()){if(!engineExe.empty()&&!engineLocation.empty()){json::Writer values;values.Write(checked[L"preview"]);ControlWallpaper(engineExe,L"applyProperties",engineLocation,L"RAW~("+values.text()+L")~END",0,0);}return S_OK;}
                        const auto bytes=ToUtf8(text);const auto path=configDir+L"\\vesper-settings.json";
                        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
                        DWORD written=0;bool ok=file!=INVALID_HANDLE_VALUE&&WriteFile(file,bytes.data(),(DWORD)bytes.size(),&written,nullptr)&&written==bytes.size();
                        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);if(ok)PostQuitMessage(0);return S_OK;
                    }).Get(),&event);
                    const auto bridge=Bridge(files,configuring,command->width,command->height);view->AddScriptToExecuteOnDocumentCreated(bridge.c_str(),nullptr);
                    return view->Navigate(Url(document.base.file).c_str());
                }).Get());
            }).Get());
        if(FAILED(hr)){Fail(L"WebView2 could not start",hr);return false;}return true;
    }
    bool OpenEngine() {
        engine=true;started=GetTickCount64();status->fps=120.f;status->scale=1;
        engineExe=RunningWallpaperEngine();if(engineExe.empty()){Fail(L"Wallpaper Engine must be running in this user session");return false;}
        wchar_t temp[32768]{};if(!GetTempPathW((DWORD)std::size(temp),temp)){Fail(L"scene cache path unavailable");return false;}
        profile=std::wstring(temp)+L"Vesper.Engine."+RandomHex(12);
        HANDLE token=nullptr;DWORD count=0;
        if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)){Fail(L"scene renderer identity unavailable");return false;}
        GetTokenInformation(token,TokenUser,nullptr,0,&count);std::vector<BYTE> user(count);
        LPWSTR sid=nullptr;const bool identity=GetTokenInformation(token,TokenUser,user.data(),count,&count)&&
            ConvertSidToStringSidW(((TOKEN_USER *)user.data())->User.Sid,&sid);CloseHandle(token);
        if(!identity){Fail(L"scene renderer identity unavailable");return false;}
        const auto access=L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;"+std::wstring(sid)+L")";LocalFree(sid);
        PSECURITY_DESCRIPTOR sd=nullptr;
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(access.c_str(),SDDL_REVISION_1,&sd,nullptr)){Fail(L"scene cache permissions unavailable");return false;}
        SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};const BOOL made=CreateDirectoryW(profile.c_str(),&sa);LocalFree(sd);
        if(!made){Fail(L"private scene cache could not be created",HRESULT_FROM_WIN32(GetLastError()));return false;}
        for(const auto &file:files) {
            if(file.name==L"scene.xml")continue;
            std::wstring relative=file.name;std::replace(relative.begin(),relative.end(),L'/',L'\\');
            if(!scene::IsEngineAssetName(file.name)||!WriteEngineFile(profile+L"\\"+relative,file.bytes)){
                Fail(L"scene project resources could not be staged");return false;
            }
        }
        const auto project=profile+L"\\engine\\project.json";
        engineLocation=L"Vesper Scene "+std::to_wstring(GetCurrentProcessId());
        if(!ControlWallpaper(engineExe,L"openWallpaper",engineLocation,project,(int)command->width,(int)command->height,command->backgroundPreview)){
            Fail(L"Wallpaper Engine could not open the scene window");return false;
        }
        for(ULONGLONG until=GetTickCount64()+20000;GetTickCount64()<until&&!command->stop;) {
            window=FindWindowW(nullptr,engineLocation.c_str());if(window)break;Sleep(50);
        }
        if(!window){Fail(L"Wallpaper Engine scene window did not appear");return false;}
        captureAfter=GetTickCount64()+750;
        if(command->backgroundPreview) {
            const int x=GetSystemMetrics(SM_CXSCREEN)-1;
            const int y=GetSystemMetrics(SM_CYSCREEN)-1;
            SetWindowPos(window,HWND_BOTTOM,x,y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
        }
        if(const auto *file=scene::Find(files,L"engine/vesper-settings.json")) {
            json::Value state;
            if(json::Parse(FromUtf8(std::string_view((const char*)file->bytes.data(),file->bytes.size())),&state)&&state[L"properties"].IsObject()) {
                json::Writer values;values.Write(state[L"properties"]);
                if(!ControlWallpaper(engineExe,L"applyProperties",engineLocation,L"RAW~("+values.text()+L")~END",0,0)){Fail(L"Wallpaper Engine could not apply saved properties");return false;}
            }
        }
        WNDCLASSW wc{};wc.lpfnWndProc=Proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"VesperEngineCapture";
        RegisterClassW(&wc);controlWindow=CreateWindowExW(0,wc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,wc.hInstance,this);
        if(!controlWindow){Fail(L"scene capture controller could not start");return false;}
        SetTimer(controlWindow,1,16,nullptr);return true;
    }
    ~Browser() {
        if(captureStop)SetEvent(captureStop);
        if(captureThread.joinable())captureThread.join();
        if(captureSession)captureSession.Close();if(framePool)framePool.Close();
        if(captureStop)CloseHandle(captureStop);
        if(controller)controller->Close();view.Reset();controller.Reset();environment.Reset();
        if(controlWindow)DestroyWindow(controlWindow);
        if(window&&!engine)DestroyWindow(window);
        // Release WGC before asking the foreign UI thread to destroy its captured window.
        if(!engineExe.empty()&&!engineLocation.empty()&&
           !ControlWallpaper(engineExe,L"closeWallpaper",engineLocation,L"",0,0)&&window&&IsWindow(window))
            PostMessageW(window,WM_CLOSE,0,0);
        if(!profile.empty())secure::RemoveTree(profile);
    }
};
}
int wmain(int argc,wchar_t **argv) {
    i18n::Use(i18n::Preferred());
    if(argc==3&&!wcscmp(argv[1],L"--configure")) {
        RoInitialize(RO_INIT_SINGLETHREADED);
        Browser browser; scene::ipc::Command command;scene::ipc::Status status;
        browser.command=&command;browser.status=&status;browser.configuring=true;browser.configDir=argv[2];browser.gpu=false;
        command.width=GetSystemMetrics(SM_CXSCREEN);command.height=GetSystemMetrics(SM_CYSCREEN);
        std::wstring why;
        if(!scene::LoadFiles(argv[2],false,&browser.files,&browser.document,&why))return 2;
        if(browser.document.base.kind==scene::Kind::WallpaperEngine) {
            browser.engineExe=RunningWallpaperEngine();
            if(!browser.engineExe.empty()) {
                browser.engineLocation=L"Vesper Settings Preview "+RandomHex(8);
                const int width=std::min<int>(1280,command.width-480),height=std::max(360,width*9/16);
                if(ControlWallpaper(browser.engineExe,L"openWallpaper",browser.engineLocation,std::wstring(argv[2])+L"\\engine\\project.json",width,height)) {
                    for(ULONGLONG end=GetTickCount64()+10000;GetTickCount64()<end;) {if(HWND preview=FindWindowW(nullptr,browser.engineLocation.c_str())){SetWindowPos(preview,HWND_TOP,480,50,width,height,SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);break;}Sleep(50);}
                }
            }
            command.width=460;command.height=std::min<UINT>(1000,command.height);
            browser.document.base.file=L"web/editor.html";
            const std::string html="<!doctype html><html><body style='background:#202020;color:white;font:18px system-ui;padding:80px'>"+ToUtf8(i18n::Tr("ui.configure.scene"))+"</body></html>";
            browser.files.push_back({L"web/editor.html",{html.begin(),html.end()}});
        }
        int result=1;
        if(browser.Open()){MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}result=(int)msg.wParam;}
        return result;
    }
    if(argc!=6)return 1;
    HANDLE handles[5]{};for(int i=0;i<5;++i)handles[i]=(HANDLE)(uintptr_t)_wcstoui64(argv[i+1],nullptr,10);
    const auto *command=(const scene::ipc::Command *)MapViewOfFile(handles[0],FILE_MAP_READ,0,0,sizeof(scene::ipc::Command));
    if(!command||command->version!=scene::ipc::kVersion||!command->width||!command->height||command->inputBytes>scene::kMaxBundleBytes||command->outputBytes<sizeof(scene::ipc::Status)||command->outputBytes>sizeof(scene::ipc::Status)+scene::kMaxBundleBytes)return 2;
    auto *status=(scene::ipc::Status *)MapViewOfFile(handles[2],FILE_MAP_WRITE,0,0,command->outputBytes);
    const auto *data=(const uint8_t *)MapViewOfFile(handles[1],FILE_MAP_READ,0,0,command->inputBytes);if(!status||!data)return 3;
    const HRESULT com=RoInitialize(RO_INIT_SINGLETHREADED);int code=1;
    {
        Browser browser;DWORD session=0;ProcessIdToSessionId(GetCurrentProcessId(),&session);browser.gpu=session!=0;browser.command=command;browser.status=status;std::wstring why;
        if(!scene::Unpack(data,command->inputBytes,&browser.files,&why)){browser.Fail(why);return 4;}
        UnmapViewOfFile(data);
        const auto *xml=scene::Find(browser.files,L"scene.xml");
        if(!xml||!scene::Parse(std::string_view((const char *)xml->bytes.data(),xml->bytes.size()),&browser.document,&why)){browser.Fail(L"invalid wallpaper manifest");return 4;}
        browser.engine=browser.document.base.kind==scene::Kind::WallpaperEngine;
        if(!browser.engine&&browser.document.base.kind!=scene::Kind::Web){browser.Fail(L"invalid captured wallpaper kind");return 4;}
        const auto names=scene::Assets(browser.document,false);if(browser.files.size()!=names.size()+1){browser.Fail(L"unexpected wallpaper assets");return 4;}
        for(const auto &name:names)if(!scene::Find(browser.files,name)){browser.Fail(L"missing wallpaper asset");return 4;}
        ComPtr<IDXGIFactory1> factory;ComPtr<IDXGIAdapter1> adapter;
        CreateDXGIFactory1(IID_PPV_ARGS(&factory));if(!factory){browser.Fail(L"graphics factory unavailable");return 4;}
        for(UINT i=0;;++i){ComPtr<IDXGIAdapter1>a;if(FAILED(factory->EnumAdapters1(i,&a)))break;DXGI_ADAPTER_DESC1 desc{};a->GetDesc1(&desc);if(desc.AdapterLuid.LowPart==command->adapter.LowPart&&desc.AdapterLuid.HighPart==command->adapter.HighPart){adapter=a;break;}}
        HRESULT hr=adapter?D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&browser.device,nullptr,&browser.context):E_FAIL;
        ComPtr<ID3D11Device1> device1;
        if(FAILED(hr)||FAILED(browser.device.As(&device1))||FAILED(device1->OpenSharedResource1(handles[3],IID_PPV_ARGS(&browser.output)))||FAILED(browser.output.As(&browser.mutex))){browser.Fail(L"shared web texture unavailable",hr);return 4;}
        ComPtr<ID3D10Multithread> multithread;if(SUCCEEDED(browser.device.As(&multithread)))multithread->SetMultithreadProtected(TRUE);
        if(command->importing){const auto packed=scene::Pack(browser.files);if(packed.empty()||packed.size()>command->outputBytes-sizeof(*status)){browser.Fail(L"web wallpaper bundle is too large");return 4;}memcpy((uint8_t *)status+sizeof(*status),packed.data(),packed.size());status->normalizedBytes=(uint32_t)packed.size();}
        status->fps=browser.gpu?120.f:30.f;status->scale=1;
        if((browser.engine?browser.OpenEngine():browser.Open())){MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}code=(int)msg.wParam;}
    }
    if(SUCCEEDED(com))RoUninitialize();UnmapViewOfFile(command);UnmapViewOfFile(status);return code;
}
