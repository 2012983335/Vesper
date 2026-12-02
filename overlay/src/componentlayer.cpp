#include "componentlayer.h"

#include <d2d1_1helper.h>
#include <d3d10.h>

#include "animelogon/log.h"
#include "animelogon/live.h"
#include "animelogon/paths.h"
#include "animelogon/secure.h"

using Microsoft::WRL::ComPtr;

namespace {

// Serialises Direct2D's use of the immediate context with the decoder threads'.
class DeviceLock {
public:
    explicit DeviceLock(ID3D11Device *device) {
        if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&mt_)))) mt_->Enter();
    }
    ~DeviceLock() {
        if (mt_) mt_->Leave();
    }

private:
    ComPtr<ID3D10Multithread> mt_;
};

}  // namespace

bool ComponentLayer::Init(ID3D11Device *device) {
    Release();
    device_ = device;
    ComPtr<IDXGIDevice> dxgi;
    const D2D1_FACTORY_OPTIONS options{};
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&dxgi));
    if (SUCCEEDED(hr))
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options,
                               reinterpret_cast<void **>(factory_.GetAddressOf()));
    if (SUCCEEDED(hr)) hr = factory_->CreateDevice(dxgi.Get(), &d2d_);
    if (SUCCEEDED(hr)) hr = d2d_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&rasterContext_);
    if (FAILED(hr)) {
        ALOG(L"components: Direct2D unavailable (0x%08X) -- none drawn", hr);
        Release();
        return false;
    }
    return true;
}

void ComponentLayer::Release() {
    views_.clear();
    for (auto &bitmap : bitmaps_) bitmap.Reset();
    for (auto &frame : rasters_) frame={};
    rasterContext_.Reset();
    channel_.clear(); themes_.clear(); rasterAt_=channelAt_=0;
    d2d_.Reset();
    factory_.Reset();
    device_.Reset();
}

bool ComponentLayer::Add(const animelogon::skin::Resolved &drawing, const animelogon::ClockStyle &style,
                         const animelogon::RegionalFormat &format, size_t *index) {
    if (!d2d_) return false;
    auto view = std::make_unique<animelogon::SkinView>();
    if (!view->Init(d2d_.Get())) return false;
    view->Set(drawing, style, format);
    *index = views_.size();
    views_.push_back(std::move(view));
    return true;
}

void ComponentLayer::SetData(const animelogon::data::Snapshot &snapshot) {
    for (auto &view : views_) view->SetData(snapshot);
}

void ComponentLayer::SetAudio(const animelogon::spectrum::Frame &frame) {
    for (auto &view : views_)
        if (view->Listens()) view->SetAudio(frame);
}

bool ComponentLayer::Listens() const {
    for (const auto &view : views_)
        if (view->Listens()) return true;
    return false;
}

bool ComponentLayer::Moving() const {
    for (const auto &view : views_)
        if (view->Moving()) return true;
    return false;
}

bool ComponentLayer::Tick() {
    bool changed = false;
    for (auto &view : views_) changed = view->Tick() || changed;
    const auto now=GetTickCount64();
    if (session_!=0xffffffff && now-channelAt_>=500) {
        channelAt_=now;
        std::vector<uint8_t> bytes;
        animelogon::live::Live live;
        const auto path=animelogon::live::Path();
        std::wstring why;
        std::wstring channel;
        if ((!animelogon::paths::Sandbox().empty() || animelogon::secure::IsTrusted(path,&why)) &&
            animelogon::secure::ReadFileBytes(path,&bytes,animelogon::live::kMaxBytes) &&
            animelogon::live::Parse(std::string_view((const char*)bytes.data(),bytes.size()),&live) && live.session==session_)
            channel=live.raster;
        channel_=channel;
    }
    if (now-rasterAt_>=100) {
        rasterAt_=now;
        for (size_t slot=0;slot<rasters_.size();++slot) {
            animelogon::raster::Frame frame;
            bool busy=false;
            const bool available=animelogon::raster::Read(channel_,session_,slot,&frame,&busy);
            auto &previous=rasters_[slot];
            if (available) {
                const auto &a=previous.header, &b=frame.header;
                if (previous.pixels.empty() || a.sequence!=b.sequence || a.width!=b.width || a.height!=b.height ||
                    a.x!=b.x || a.y!=b.y || a.size!=b.size || a.opacity!=b.opacity || wcscmp(a.theme,b.theme)) {
                    previous=std::move(frame);bitmaps_[slot].Reset();changed=true;
                } else previous.header.at=b.at;
            } else if ((!busy || now-previous.header.at>3000) && !previous.pixels.empty()) { previous={};bitmaps_[slot].Reset();changed=true; }
        }
    }
    return changed;
}
void ComponentLayer::SetRaster(DWORD session, const std::vector<std::wstring> &themes) {
    session_=session; themes_=themes;
}

void ComponentLayer::SetEntrance(float seconds) {
    for (auto &view : views_) view->SetEntrance(seconds);
}

bool ComponentLayer::Entering() const {
    for (const auto &view : views_)
        if (view->Entering()) return true;
    return false;
}

bool ComponentLayer::Draw(IDXGISurface *surface, UINT width, UINT height, size_t slot, const std::vector<size_t> &which,
                          float opacity) {
    for (size_t k : which)
        if (k >= views_.size() || !views_[k]->context()) return false;
    DeviceLock lock(device_.Get());
    const D2D1_BITMAP_PROPERTIES1 props =
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    ComPtr<ID2D1Bitmap1> target;
    if (!rasterContext_ || FAILED(rasterContext_->CreateBitmapFromDxgiSurface(surface, &props, &target))) return false;
    bool ok = true;
    for (size_t k : which) ok = views_[k]->Draw(target.Get(), width, height, slot, opacity) && ok;
    if (slot<themes_.size()) {
        rasterContext_->SetTarget(target.Get());
        rasterContext_->SetDpi(96,96);
        rasterContext_->SetTransform(D2D1::Matrix3x2F::Identity());
        rasterContext_->BeginDraw();
        for (size_t k=0;k<rasters_.size();++k) {
            const auto &frame=rasters_[k]; const auto &h=frame.header;
            if (frame.pixels.empty() || h.theme!=themes_[slot]) continue;
            if (!bitmaps_[k]) {
                const auto properties=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
                if (FAILED(rasterContext_->CreateBitmap(D2D1::SizeU(h.width,h.height),frame.pixels.data(),h.width*4,properties,&bitmaps_[k]))) continue;
            }
            const float tall=(float)(height*h.size/100), wide=tall*h.width/h.height;
            const float x=(float)(width*h.x/100), y=(float)(height*h.y/100);
            rasterContext_->DrawBitmap(bitmaps_[k].Get(),D2D1::RectF(x-wide/2,y-tall/2,x+wide/2,y+tall/2),
                opacity*h.opacity/255.0f,D2D1_INTERPOLATION_MODE_LINEAR);
        }
        ok=SUCCEEDED(rasterContext_->EndDraw()) && ok;
        rasterContext_->SetTarget(nullptr);
    }
    return ok;
}
