// Exercises real skin pixels through the service packet/relay and the lock-screen D2D layer.
#include "rainmeterlive.h"
#include "componentlayer.h"
#include "animelogon/raster.h"
#include "animelogon/live.h"
#include "animelogon/paths.h"
#include "animelogon/bitmap.h"
#include "animelogon/text.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
using Microsoft::WRL::ComPtr;
using namespace animelogon;
namespace fs=std::filesystem;
int wmain(int argc,wchar_t **argv) {
    if (argc!=4 && argc!=5) return 2;
    paths::UseSandbox(argv[1]);
    if (!paths::CreateDirectories(paths::DataDir())) return 3;
    const auto entries=app::RainmeterEntries(argv[2]);
    if (entries.empty()) return 3;
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    const fs::path output=argv[3];fs::create_directories(output);
    live::Live status;status.session=123;status.raster=RandomHex(16);
    const auto text=live::Serialize(status,true);
    std::ofstream liveFile(live::Path(),std::ios::binary);liveFile<<text;liveFile.close();
    raster::Relay relay;relay.Reset(status.raster,status.session);
    app::RainmeterLive skins;skins.SetEntries({entries.front()});
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context))) return 4;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=1280;desc.Height=720;desc.MipLevels=desc.ArraySize=1;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count=1;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture,staging;ComPtr<IDXGISurface> surface;ComPtr<ID3D11RenderTargetView> target;
    if (FAILED(device->CreateTexture2D(&desc,nullptr,&texture)) || FAILED(texture.As(&surface)) ||
        FAILED(device->CreateRenderTargetView(texture.Get(),nullptr,&target))) return 4;
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&desc,nullptr,&staging))) return 4;
    ComponentLayer layer;
    if (!layer.Init(device.Get())) return 4;
    layer.SetRaster(status.session,{argv[2]});
    uint32_t sequence=0;std::vector<uint8_t> before;raster::Frame held;
    for (int shot=0;shot<2;++shot) {
        rainmeter::Frame source;std::wstring error;
        const auto began=GetTickCount64();
        while (!skins.Read(entries.front().id,&source,&error) || source.sequence==sequence) {
            if (GetTickCount64()-began>15000) { std::wcerr<<error;return 5; }
            Sleep(100);
        }
        if (!shot) { Sleep(1000);skins.Read(entries.front().id,&source,&error); } // Exclude the initial native fade from the movement check.
        sequence=source.sequence;
        raster::Frame sending;
        sending.header.width=source.width;sending.header.height=source.height;sending.header.sequence=source.sequence;
        sending.header.opacity=source.opacity;sending.header.x=entries.front().x;sending.header.y=entries.front().y;sending.header.size=entries.front().size;
        wcscpy_s(sending.header.theme,argv[2]);sending.pixels=std::move(source.bgra);
        held=sending;
        const auto packet=raster::Packet(sending);raster::Frame received;
        if (!raster::Parse(packet.data(),packet.size(),&received) || !relay.Write(received)) return 6;
        layer.Tick();
        const float black[4]={0,0,0,1};context->ClearRenderTargetView(target.Get(),black);
        if (!layer.Draw(surface.Get(),1280,720,0,{})) return 7;
        context->CopyResource(staging.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped))) return 8;
        std::vector<uint8_t> pixels(1280*720*4);
        for (size_t y=0;y<720;++y) memcpy(pixels.data()+y*1280*4,(const uint8_t*)mapped.pData+y*mapped.RowPitch,1280*4);
        context->Unmap(staging.Get(),0);
        size_t visible=0;for (size_t p=0;p<pixels.size();p+=4) if (pixels[p] || pixels[p+1] || pixels[p+2]) ++visible;
        if (visible<50) return 9;
        const auto bmp=bitmap::Build(1280,720,pixels.data(),pixels.size());
        std::ofstream file(output/(std::to_wstring(shot)+L".bmp"),std::ios::binary);
        file.write((const char*)bmp.data(),bmp.size());
        std::cout<<"sequence="<<sequence<<" visible="<<visible<<'\n';
        if (!shot) before=std::move(pixels);
        else if (before==pixels) return 10;
        Sleep(1500);
    }
    if (argc==5) {
        Sleep(3200);
        if (!relay.Write(held)) return 11;
        layer.Tick(); // A fresh delivery of the same pixels must refresh their lifetime too.
        Sleep(110);
        HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,nullptr),release=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        std::thread writer([&] {
            HANDLE mutex=OpenMutexW(SYNCHRONIZE|MUTEX_MODIFY_STATE,FALSE,(L"Local\\Vesper.Raster."+status.raster+L".0.lock").c_str());
            WaitForSingleObject(mutex,INFINITE);SetEvent(ready);WaitForSingleObject(release,INFINITE);
            ReleaseMutex(mutex);CloseHandle(mutex);
        });
        WaitForSingleObject(ready,2000);
        const bool discarded=layer.Tick();
        SetEvent(release);writer.join();CloseHandle(ready);CloseHandle(release);
        if (discarded) { std::cout<<"FAIL: fresh unchanged frame disappeared during writer contention\n";return 12; }
        std::cout<<"PASS: fresh unchanged frame survives writer contention\n";
    }
    skins.SetEntries({});
    std::cout<<"skin -> packet -> relay -> offscreen ComponentLayer: passed (not Windows lock screen)\n";
    return 0;
}
