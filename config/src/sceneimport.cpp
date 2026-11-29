#include "sceneimport.h"
#include "animelogon/i18n.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <set>
#include "animelogon/bitmap.h"
#include "animelogon/components.h"
#include "animelogon/image.h"
#include "animelogon/log.h"
#include "animelogon/paths.h"
#include "animelogon/scenehost.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
#include "animelogon/theme.h"
#include "transcode.h"
#include "json.h"
#include "workshop.h"
using Microsoft::WRL::ComPtr;
using namespace animelogon;
namespace staging {
namespace {
Result Error(const std::wstring &why) { Result r; r.error = animelogon::i18n::Tr("scene_import.error", {{L"why", why}}); return r; }
bool Write(const std::wstring &path, const std::vector<uint8_t> &bytes) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = bytes.size() <= MAXDWORD && WriteFile(h, bytes.data(), (DWORD)bytes.size(), &n, nullptr) && n == bytes.size();
    CloseHandle(h); if (!ok) DeleteFileW(path.c_str()); return ok;
}
bool Text(const std::wstring &path, const std::string &s) {
    return Write(path, {(const uint8_t *)s.data(), (const uint8_t *)s.data()+s.size()});
}
bool MediaFoundation() {
    static const bool ready = [] {
        HMODULE m = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return false;
        FreeLibrary(m); return SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    }();
    return ready;
}
std::pair<int,int> TrialSize() {
    RECT wall{}; std::pair<int,int> largest{1920,1080}; int64_t area = 0;
    DISPLAY_DEVICEW display{}; display.cb = sizeof(display);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr,i,&display,0); ++i) {
        if (!(display.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        DEVMODEW mode{}; mode.dmSize = sizeof(mode);
        if (!EnumDisplaySettingsW(display.DeviceName,ENUM_CURRENT_SETTINGS,&mode)) continue;
        const int w = mode.dmPelsWidth, h = mode.dmPelsHeight;
        RECT rect{mode.dmPosition.x,mode.dmPosition.y,mode.dmPosition.x+w,mode.dmPosition.y+h};
        UnionRect(&wall,&wall,&rect);
        if ((int64_t)w*h > area) { largest = {w,h}; area = (int64_t)w*h; }
    }
    if (LoadSettings(false).monitorMode == MonitorMode::Span && area) largest = {wall.right-wall.left,wall.bottom-wall.top};
    return largest;
}
using Picture = image::Picture;
bool FirstFrame(const std::wstring &path, Picture *out) {
    if (!MediaFoundation()) return false;
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFSourceReader> reader;
    ComPtr<IMFMediaType> wanted;
    if (FAILED(MFCreateAttributes(&attributes, 1)) ||
        FAILED(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE)) ||
        FAILED(MFCreateSourceReaderFromURL(path.c_str(), attributes.Get(), &reader)) ||
        FAILED(reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE)) ||
        FAILED(reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE)) ||
        FAILED(MFCreateMediaType(&wanted)) || FAILED(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
        FAILED(wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
        FAILED(reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, wanted.Get())))
        return false;
    for (int tries = 0; tries < 64; ++tries) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, nullptr, &sample)) ||
            (flags & MF_SOURCE_READERF_ENDOFSTREAM))
            return false;
        if (!sample) continue;
        ComPtr<IMFMediaType> type;
        UINT32 width = 0, height = 0;
        if (FAILED(reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type)) ||
            FAILED(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height)) || !width || !height)
            return false;
        // The picture may be smaller than the decoded frame, which is padded to whole macroblocks.
        MFVideoArea area{};
        UINT32 left = 0, top = 0, w = width, h = height;
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8 *)&area, sizeof(area), nullptr))) {
            left = (UINT32)std::clamp((int)area.OffsetX.value, 0, (int)width-1);
            top = (UINT32)std::clamp((int)area.OffsetY.value, 0, (int)height-1);
            if (area.Area.cx <= 0 || area.Area.cy <= 0) return false;
            w = std::min<UINT32>((UINT32)area.Area.cx, width - left);
            h = std::min<UINT32>((UINT32)area.Area.cy, height - top);
        }
        // The video processor's buffer may be a 2-D one, which knows its pitch, or a plain one,
        // whose rows are as the media type's stride says: negative when they run bottom up.
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMF2DBuffer> twoD;
        BYTE *scan0 = nullptr;
        LONG pitch = 0;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) return false;
        if (SUCCEEDED(buffer.As(&twoD))) {
            if (FAILED(twoD->Lock2D(&scan0, &pitch))) return false;
        } else {
            UINT32 stride = 0;
            pitch = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? (LONG)(INT32)stride : (LONG)(width * 4);
            BYTE *base = nullptr;
            DWORD length = 0;
            if (FAILED(buffer->Lock(&base, nullptr, &length))) return false;
            const size_t span = (size_t)std::abs(pitch);
            if (span < (size_t)width * 4 || length < span * height) {
                buffer->Unlock();
                return false;
            }
            scan0 = pitch < 0 ? base + span * (height - 1) : base;
        }
        out->width = w;
        out->height = h;
        out->bgra.resize((size_t)w * h * 4);
        for (UINT32 y = 0; y < h; ++y)
            memcpy(&out->bgra[(size_t)y * w * 4], scan0 + (ptrdiff_t)(top + y) * pitch + (size_t)left * 4, (size_t)w * 4);
        if (twoD) twoD->Unlock2D();
        else buffer->Unlock();
        for (size_t i = 3; i < out->bgra.size(); i += 4) out->bgra[i] = 0xFF;
        return true;
    }
    return false;
}
}
Result SceneWallpaper(package::Reader &reader, const std::wstring &dir, const std::wstring &name,
                      const std::atomic<bool> &cancel, const Progress &progress) {
    scene::Files files; scene::Document d; std::wstring why;
    const auto *xml = reader.Find("scene.xml");
    scene::File manifest{L"scene.xml", {}};
    if (!xml || !reader.Read(*xml, package::kMaxXmlBytes, &manifest.bytes, &why) ||
        !scene::Parse(std::string_view((const char *)manifest.bytes.data(), manifest.bytes.size()), &d, &why))
        return Error(why.empty() ? animelogon::i18n::Tr("scene_import.no_xml") : why);
    files.push_back(std::move(manifest));
    const auto names = scene::Assets(d, false);
    for (const auto &entry : reader.Entries())
        if (entry.name != "scene.xml" && entry.name != "preview.png" &&
            std::find(names.begin(),names.end(),FromUtf8(entry.name)) == names.end()) return Error(animelogon::i18n::Tr("scene_import.unused"));
    WallpaperInfo info; info.kind = WallpaperKind::Scene; info.name = name.empty() ? d.name : name;
    info.sourceName = d.name; SYSTEMTIME st{}; GetLocalTime(&st);
    info.importedAt = Format(L"%04u-%02u-%02uT%02u:%02u:%02u", st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
    info.width = 1920; info.height = 1080;
    if (!paths::CreateDirectories(dir)) return Error(animelogon::i18n::Tr("error.temp_dir"));
    size_t total = files.front().bytes.size();
    for (const auto &asset : names) {
        const auto *entry = reader.Find(ToUtf8(asset));
        if (!entry) return Error(animelogon::i18n::Tr("scene_import.missing", {{L"name", asset}}));
        if (d.base.kind == scene::Kind::Video && asset == d.base.file) {
            const std::wstring scratch = dir + L"-source", source = scratch + L"\\video.mp4";
            if (!paths::CreateDirectories(scratch) || !reader.Extract(*entry, source, &why)) {
                secure::RemoveTree(scratch); return Error(animelogon::i18n::Tr("scene_import.video"));
            }
            const auto video = transcode::Run(source, dir, info.name, cancel, progress); secure::RemoveTree(scratch);
            if (!video.ok) return Error(video.error);
            info.sceneVideo = true; info.hasAudio = video.info.hasAudio;
            info.frameRateNum = video.info.frameRateNum; info.frameRateDen = video.info.frameRateDen; info.durationMs = video.info.durationMs;
            DeleteFileW((dir+L"\\wallpaper.ini").c_str());
            image::Picture poster;
            if (!FirstFrame(dir+L"\\video.mp4", &poster)) return Error(animelogon::i18n::Tr("scene_import.first_frame"));
            files.push_back({L"images/video.bmp", bitmap::Build(poster.width,poster.height,poster.bgra.data(),poster.bgra.size())});
        } else {
            scene::File f{asset, {}};
            const size_t limit = entry->extension == "hlsl" ? scene::kMaxShaderBytes : entry->extension == "json" ? scene::kMaxLottieBytes : package::kMaxPictureBytes;
            if (!reader.Read(*entry,limit,&f.bytes,&why) || (total += f.bytes.size()) > scene::kMaxBundleBytes)
                return Error(animelogon::i18n::Tr("scene_import.too_large"));
            files.push_back(std::move(f));
        }
    }
    if (cancel) return Error(animelogon::i18n::Tr("error.cancelled"));
    ComPtr<ID3D11Device> device; scene::Host renderer;
    const auto [trialWidth,trialHeight] = TrialSize();
    const double posterScale = std::min({1.0,1920.0/trialWidth,1080.0/trialHeight});
    info.width = std::max(1,(int)std::lround(trialWidth*posterScale));
    info.height = std::max(1,(int)std::lround(trialHeight*posterScale));
    if (!scene::Device(&device, &why) || !renderer.Start(device.Get(), files, trialWidth, trialHeight, true, &why)) return Error(why);
    const ULONGLONG deadline = GetTickCount64()+30000;
    while (!renderer.Ready() && GetTickCount64()<deadline && !cancel) {
        renderer.Poll(); if (renderer.Failed(&why)) return Error(why); Sleep(5);
    }
    if (cancel) return Error(animelogon::i18n::Tr("error.cancelled"));
    if (!renderer.Ready()) return Error(animelogon::i18n::Tr("scene_import.timeout"));
    scene::Files normalized;
    if (!renderer.Normalized(&normalized,&why)) return Error(why);
    scene::Tier tier;
    const float milliseconds = renderer.Milliseconds();
    if (!renderer.Profile(&tier) || !std::isfinite(milliseconds) || milliseconds < 0 || milliseconds > 10000) return Error(animelogon::i18n::Tr("scene_import.tier"));
    info.sceneTrialWidth = trialWidth; info.sceneTrialHeight = trialHeight;
    info.sceneFps = tier.fps; info.sceneScale = (int)std::lround(tier.scale*100);
    info.sceneP95Us = (int)std::lround(milliseconds*1000);
    std::vector<uint8_t> still;
    if (trialWidth == info.width && trialHeight == info.height) still = renderer.Bitmap(&why);
    else {
        renderer.Stop();
        scene::Tier poster{true,0,1};
        if (!renderer.Start(device.Get(),normalized,info.width,info.height,false,&why,poster)) return Error(why);
        const ULONGLONG until = GetTickCount64()+30000;
        while (!renderer.Ready() && GetTickCount64()<until && !cancel) {
            renderer.Poll(); if (renderer.Failed(&why)) return Error(why); Sleep(5);
        }
        if (cancel) return Error(animelogon::i18n::Tr("error.cancelled"));
        if (!renderer.Ready()) return Error(animelogon::i18n::Tr("scene_import.still_timeout"));
        still = renderer.Bitmap(&why);
    }
    if (still.empty()) return Error(animelogon::i18n::Tr("scene_import.still"));
    // Copy and recheck the child's envelope before making paths from it.
    const auto *sceneXml = scene::Find(normalized,L"scene.xml"); scene::Document checked;
    if (!sceneXml || !scene::Parse(std::string_view((const char *)sceneXml->bytes.data(),sceneXml->bytes.size()),&checked,&why))
        return Error(animelogon::i18n::Tr("scene_import.invalid"));
    auto expected = scene::Assets(checked,true);
    if (checked.base.kind == scene::Kind::Video)
        expected.erase(std::remove(expected.begin(),expected.end(),checked.base.file),expected.end());
    expected.push_back(L"scene.xml");
    if (normalized.size() != expected.size()) return Error(animelogon::i18n::Tr("scene_import.unexpected"));
    for (const auto &f : normalized) {
        if (std::find(expected.begin(),expected.end(),f.name) == expected.end()) return Error(animelogon::i18n::Tr("scene_import.unexpected"));
        std::wstring path = dir+L"\\"+f.name; std::replace(path.begin(),path.end(),L'/',L'\\');
        if (!paths::CreateDirectories(path.substr(0,path.find_last_of(L'\\'))) || !Write(path,f.bytes)) return Error(animelogon::i18n::Tr("error.temp_file"));
    }
    if (!Write(dir+L"\\still.bmp",still) || !Text(dir+L"\\wallpaper.ini",ToUtf8(SerializeWallpaperInfo(info)))) return Error(animelogon::i18n::Tr("scene_import.save_still"));
    ALOG(L"import: scene trial p95 %.2f ms at %dx%d, %d fps, %.2f scale", milliseconds,trialWidth,trialHeight,tier.fps,tier.scale);
    Result r; r.ok = true; r.name = info.name; if (progress) progress(1); return r;
}
Result Scene(const std::wstring &source, const std::wstring &dir, const std::atomic<bool> &cancel, const Progress &progress) {
    if (!kTakesScenes) {
        Result r; r.error = animelogon::i18n::Tr("scene_import.unsupported"); return r;
    }
    package::Reader reader; std::wstring why;
    if (!reader.Open(source,&why)) return Error(reader.Compressed() ? animelogon::i18n::Tr("scene_import.compressed") : why);
    const auto r = SceneWallpaper(reader,dir+L"\\wallpaper",L"",cancel,progress);
    if (!r.ok) return r;
    theme::Theme t; t.name = r.name.substr(0,40); t.wallpaper = L"wallpaper.alscene";
    t.components.push_back({kClockComponent,kClockComponent,true,{}});
    if (!Text(dir+L"\\theme.xml",theme::Normalize(t))) return Error(animelogon::i18n::Tr("scene_import.save_theme"));
    return r;
}
Result WebWallpaper(const std::wstring &source, const std::wstring &dir, const std::wstring &named,
                    const std::atomic<bool> &cancel, const Progress &progress) {
    std::vector<uint8_t> bytes;
    json::Value project;
    if(!secure::ReadFileBytes(source,&bytes,1024*1024))return Error(animelogon::i18n::Tr("ui.import.native.01").c_str());
    std::string_view projectText((const char *)bytes.data(),bytes.size());
    if(projectText.size()>=3&&projectText.substr(0,3)=="\xEF\xBB\xBF")projectText.remove_prefix(3);
    if(!json::Parse(FromUtf8(projectText),&project) ||
       !EqualsNoCase(project[L"type"].Str(),L"web"))
        return Error(animelogon::i18n::Tr("ui.import.native.02").c_str());
    const auto entry=L"web/"+project[L"file"].Str();
    const auto dot=entry.find_last_of(L'.');
    if(!scene::IsWebAssetName(entry) || dot==std::wstring::npos ||
       (!EqualsNoCase(entry.substr(dot),L".html")&&!EqualsNoCase(entry.substr(dot),L".htm")))return Error(animelogon::i18n::Tr("ui.import.native.03").c_str());
    const auto root=source.substr(0,source.find_last_of(L"\\/"));
    scene::Files files;size_t total=0;std::wstring why;
    std::function<bool(const std::wstring &,int)> collect=[&](const std::wstring &relative,int depth) {
        if(depth>32){why=animelogon::i18n::Tr("ui.import.native.04").c_str();return false;}
        const auto path=root+L"\\"+relative;
        WIN32_FIND_DATAW data{};HANDLE find=FindFirstFileW((path+L"\\*").c_str(),&data);
        if(find==INVALID_HANDLE_VALUE){why=animelogon::i18n::Tr("ui.import.native.05").c_str();return false;}
        bool ok=true;
        do {
            const std::wstring leaf=data.cFileName;if(leaf==L"."||leaf==L"..")continue;
            if(cancel){why=animelogon::i18n::Tr("ui.import.native.06").c_str();ok=false;break;}
            const auto name=relative.empty()?leaf:relative+L"/"+leaf;
            if(data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT){why=animelogon::i18n::Tr("ui.import.native.07").c_str();ok=false;break;}
            if(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){if(!collect(name,depth+1)){ok=false;break;}continue;}
            if(!scene::IsWebAssetName(L"web/"+name)||files.size()>=253){why=animelogon::i18n::Tr("ui.import.native.08").c_str();ok=false;break;}
            const uint64_t size=((uint64_t)data.nFileSizeHigh<<32)|data.nFileSizeLow;
            if(size>scene::kMaxBundleBytes || total+size+64*1024>scene::kMaxBundleBytes){why=animelogon::i18n::Tr("ui.import.native.09").c_str();ok=false;break;}
            std::wstring disk=root+L"\\"+name;std::replace(disk.begin(),disk.end(),L'/',L'\\');
            scene::File file{L"web/"+name,{}};
            if(!secure::ReadFileBytes(disk,&file.bytes,scene::kMaxBundleBytes-total-64*1024)){why=animelogon::i18n::Tr("ui.import.native.10").c_str();ok=false;break;}
            total+=file.bytes.size();files.push_back(std::move(file));
        }while(FindNextFileW(find,&data));
        FindClose(find);return ok;
    };
    if(!collect(L"",0))return Error(why);
    if(!scene::Find(files,L"web/vesper-settings.json")) {
        const auto saved=ToUtf8(app::workshop::SavedProperties(source));
        files.push_back({L"web/vesper-settings.json",{saved.begin(),saved.end()}});
    }
    if(!scene::Find(files,entry)||!scene::Find(files,L"web/project.json"))return Error(animelogon::i18n::Tr("ui.import.native.11").c_str());
    std::wstring name=named.empty()?project[L"title"].Str(animelogon::i18n::Tr("ui.import.native.12").c_str()):named;
    if(Trim(name).empty())name=animelogon::i18n::Tr("ui.import.native.12").c_str();
    for(auto &c:name)if(c<32||c==127)c=L' ';
    name=std::wstring(Trim(name));
    if(name.size()>40){size_t end=40;if(IS_HIGH_SURROGATE(name[end-1]))--end;name.resize(end);}
    xml::Element manifest{L"scene",{{L"format",L"1"},{L"name",name}},{{L"base",{{L"web",entry}}, {},1}},1};
    for(const auto &file:files)manifest.children.push_back({L"asset",{{L"src",file.name}}, {},1});
    const auto text=xml::Write(manifest);
    scene::Document checked;
    if(!scene::Parse(text,&checked,&why))return Error(why);
    files.insert(files.begin(),{L"scene.xml",{text.begin(),text.end()}});
    if(progress)progress(.2);
    const auto [displayWidth,displayHeight]=TrialSize();const double scale=std::min({1.,1920./displayWidth,1080./displayHeight});
    const int width=std::max(1,(int)(displayWidth*scale)),height=std::max(1,(int)(displayHeight*scale));
    ComPtr<ID3D11Device> device;scene::Host renderer;
    if(!scene::Device(&device,&why)||!renderer.Start(device.Get(),files,width,height,false,&why,scene::Tier{true,30,1},{},true))return Error(why);
    const auto until=GetTickCount64()+30000;
    while(!renderer.Ready()&&GetTickCount64()<until&&!cancel){renderer.Poll();if(renderer.Failed(&why))return Error(why);Sleep(10);}
    if(cancel)return Error(animelogon::i18n::Tr("ui.import.native.06").c_str());
    if(!renderer.Ready())return Error(animelogon::i18n::Tr("ui.import.native.13").c_str());
    // These Spine projects open with a camera zoom. Save their settled pose as the
    // fallback image instead of freezing the character's forehead on sign-in.
    if(scene::Find(files,L"web/loadJson.json")&&scene::Find(files,L"web/default-bundle.json")) {
        renderer.SetRunning(true,{});const auto start=GetTickCount64(),settled=start+8000;
        while(GetTickCount64()<settled&&!cancel) {
            renderer.Poll();if(renderer.Failed(&why))return Error(why);
            if(progress)progress(.2+.6*(GetTickCount64()-start)/8000.);Sleep(10);
        }
        if(cancel)return Error(animelogon::i18n::Tr("ui.import.native.06").c_str());
    }
    const auto still=renderer.Bitmap(&why);if(still.empty())return Error(why);
    if(!paths::CreateDirectories(dir))return Error(animelogon::i18n::Tr("ui.import.native.14").c_str());
    for(const auto &file:files){auto path=dir+L"\\"+file.name;std::replace(path.begin(),path.end(),L'/',L'\\');
        if(!paths::CreateDirectories(path.substr(0,path.find_last_of(L'\\')))||!Write(path,file.bytes))return Error(animelogon::i18n::Tr("ui.import.native.15").c_str());}
    WallpaperInfo info;info.kind=WallpaperKind::Scene;info.name=name;info.sourceName=L"Wallpaper Engine Web";info.width=width;info.height=height;
    info.sceneTrialWidth=width;info.sceneTrialHeight=height;info.sceneFps=120;info.sceneP95Us=(int)(renderer.Milliseconds()*1000);
    SYSTEMTIME now{};GetLocalTime(&now);info.importedAt=Format(L"%04u-%02u-%02uT%02u:%02u:%02u",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    if(!Write(dir+L"\\still.bmp",still)||!Text(dir+L"\\wallpaper.ini",ToUtf8(SerializeWallpaperInfo(info))))return Error(animelogon::i18n::Tr("ui.import.native.16").c_str());
    if(progress)progress(1);Result result;result.ok=true;result.name=name;return result;
}
Result EngineProject(const std::wstring &source,const std::wstring &dir,const std::wstring &named,
                     const std::atomic<bool> &cancel,const Progress &progress) {
    std::vector<uint8_t> projectBytes;json::Value project;
    if(!secure::ReadFileBytes(source,&projectBytes,1024*1024))return Error(animelogon::i18n::Tr("ui.import.native.17").c_str());
    std::string_view projectText((const char *)projectBytes.data(),projectBytes.size());
    if(projectText.size()>=3&&projectText.substr(0,3)=="\xEF\xBB\xBF")projectText.remove_prefix(3);
    if(!json::Parse(FromUtf8(projectText),&project)||
       !EqualsNoCase(project[L"type"].Str(),L"scene"))return Error(animelogon::i18n::Tr("ui.import.native.18").c_str());
    const auto root=source.substr(0,source.find_last_of(L"\\/"));
    scene::Files files;size_t total=0;std::wstring why;
    std::function<bool(const std::wstring &,const std::wstring &,int)> collect=
        [&](const std::wstring &relative,const std::wstring &folder,int depth) {
            if(depth>32){why=animelogon::i18n::Tr("ui.import.native.19").c_str();return false;}
            WIN32_FIND_DATAW data{};HANDLE find=FindFirstFileW((folder+L"\\*").c_str(),&data);
            if(find==INVALID_HANDLE_VALUE){why=animelogon::i18n::Tr("ui.import.native.20").c_str();return false;}
            bool ok=true;
            do {
                const std::wstring leaf=data.cFileName;if(leaf==L"."||leaf==L"..")continue;
                if(cancel){why=animelogon::i18n::Tr("ui.import.native.06").c_str();ok=false;break;}
                if(data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT){why=animelogon::i18n::Tr("ui.import.native.21").c_str();ok=false;break;}
                const std::wstring rel=relative.empty()?leaf:relative+L"/"+leaf;
                if(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) {if(!collect(rel,folder+L"\\"+leaf,depth+1)){ok=false;break;}continue;}
                const std::wstring asset=L"engine/"+rel;
                if(!scene::IsEngineAssetName(asset)||files.size()>=253){why=animelogon::i18n::Tr("ui.import.native.22").c_str();ok=false;break;}
                scene::File file{asset,{}};
                if(!secure::ReadFileBytes(folder+L"\\"+leaf,&file.bytes,scene::kMaxBundleBytes)||file.bytes.empty()||
                   file.bytes.size()>scene::kMaxBundleBytes-total){why=animelogon::i18n::Tr("ui.import.native.23").c_str();ok=false;break;}
                total+=file.bytes.size();files.push_back(std::move(file));
            }while(FindNextFileW(find,&data));
            FindClose(find);return ok;
        };
    if(!collect(L"",root,0))return Error(why);
    if(!scene::Find(files,L"engine/vesper-settings.json")) {
        const auto saved=ToUtf8(app::workshop::SavedProperties(source));
        files.push_back({L"engine/vesper-settings.json",{saved.begin(),saved.end()}});
    }
    const auto *pkg=scene::Find(files,L"engine/scene.pkg");
    if(!pkg||pkg->bytes.size()<16||pkg->bytes[0]!=8||pkg->bytes[1]||pkg->bytes[2]||pkg->bytes[3]||memcmp(pkg->bytes.data()+4,"PKGV",4))
        return Error(animelogon::i18n::Tr("ui.import.native.24").c_str());
    // Validate Wallpaper Engine's package directory before retaining the opaque payload.
    auto u32=[](const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;};
    const auto &pkgBytes=pkg->bytes;const uint32_t signatureBytes=u32(pkgBytes.data());
    if(signatureBytes<8||signatureBytes>32||signatureBytes>pkgBytes.size()-8)return Error(animelogon::i18n::Tr("ui.import.native.25").c_str());
    const size_t sig=4+signatureBytes;
    if(sig+4>pkgBytes.size())return Error(animelogon::i18n::Tr("ui.import.native.26").c_str());
    const uint32_t count=u32(pkgBytes.data()+sig);
    if(count>8192)return Error(animelogon::i18n::Tr("ui.import.native.27").c_str());
    size_t at=sig+4;std::set<std::string> packageNames;std::vector<std::pair<uint64_t,uint64_t>> spans;
    for(uint32_t i=0;i<count;++i) {
        if(pkgBytes.size()-at<4)return Error(animelogon::i18n::Tr("ui.import.native.26").c_str());
        const size_t n=u32(pkgBytes.data()+at);at+=4;
        if(!n||n>1024||pkgBytes.size()-at<n+8)return Error(animelogon::i18n::Tr("ui.import.native.26").c_str());
        const std::string entry((const char *)pkgBytes.data()+at,n);if(!packageNames.insert(entry).second)return Error(animelogon::i18n::Tr("ui.import.native.28").c_str());at+=n;
        const uint64_t offset=u32(pkgBytes.data()+at),size=u32(pkgBytes.data()+at+4);at+=8;spans.push_back({offset,size});
    }
    if(at>pkgBytes.size())return Error(animelogon::i18n::Tr("ui.import.native.26").c_str());
    const uint64_t dataSize=pkgBytes.size()-at;
    for(const auto &[offset,size]:spans)if(offset>dataSize||size>dataSize-offset)return Error(animelogon::i18n::Tr("ui.import.native.29").c_str());
    if(!scene::Find(files,L"engine/project.json"))return Error(animelogon::i18n::Tr("ui.import.native.30").c_str());
    if(progress)progress(.4);
    std::wstring name=named.empty()?project[L"title"].Str(animelogon::i18n::Tr("ui.import.native.31").c_str()):named;
    if(Trim(name).empty())name=animelogon::i18n::Tr("ui.import.native.31").c_str();for(auto &c:name)if(c<32||c==127)c=L' ';
    name=std::wstring(Trim(name));if(name.size()>40){size_t end=40;if(IS_HIGH_SURROGATE(name[end-1]))--end;name.resize(end);}
    std::vector<std::wstring> assetNames;assetNames.reserve(files.size());
    for(const auto &f:files)assetNames.push_back(f.name);
    std::wstring preview=project[L"preview"].Str();
    const scene::File *picture=nullptr;
    if(scene::IsEngineAssetName(L"engine/"+preview))picture=scene::Find(files,L"engine/"+preview);
    if(!picture)for(const auto &f:files)if(f.name.find_last_of(L'.')!=std::wstring::npos) {
        const auto ext=f.name.substr(f.name.find_last_of(L'.'));
        if(EqualsNoCase(ext,L".jpg")||EqualsNoCase(ext,L".jpeg")||EqualsNoCase(ext,L".png")||EqualsNoCase(ext,L".gif")||EqualsNoCase(ext,L".webp")||EqualsNoCase(ext,L".bmp")){picture=&f;break;}
    }
    image::Picture poster;
    if(!picture||image::NormalizeBytes(picture->bytes.data(),picture->bytes.size(),&poster,&why)!=image::Status::Ok)
        return Error(animelogon::i18n::Tr("ui.import.native.32").c_str());
    auto still=bitmap::Build(poster.width,poster.height,poster.bgra.data(),poster.bgra.size());
    if(still.empty())return Error(animelogon::i18n::Tr("ui.import.native.33").c_str());
    xml::Element manifest{L"scene",{{L"format",L"1"},{L"name",name}},{{L"base",{{L"wallpaper-engine",L"engine/project.json"}}, {},1}},1};
    for(const auto &asset:assetNames)manifest.children.push_back({L"asset",{{L"src",asset}}, {},1});
    const auto xml=xml::Write(manifest);scene::Document checked;
    if(!scene::Parse(xml,&checked,&why))return Error(why);
    files.insert(files.begin(),{L"scene.xml",{xml.begin(),xml.end()}});
    if(!paths::CreateDirectories(dir))return Error(animelogon::i18n::Tr("ui.import.native.34").c_str());
    for(size_t i=0;i<files.size();++i) {
        if(cancel)return Error(animelogon::i18n::Tr("ui.import.native.06").c_str());
        auto path=dir+L"\\"+files[i].name;std::replace(path.begin(),path.end(),L'/',L'\\');
        if(!paths::CreateDirectories(path.substr(0,path.find_last_of(L'\\')))||!Write(path,files[i].bytes))return Error(animelogon::i18n::Tr("ui.import.native.35").c_str());
        if(progress&&!files.empty())progress(.4+.5*(double)i/files.size());
    }
    WallpaperInfo info;info.kind=WallpaperKind::Scene;info.name=name;info.sourceName=L"Wallpaper Engine Scene";
    info.width=poster.width;info.height=poster.height;info.sceneTrialWidth=poster.width;info.sceneTrialHeight=poster.height;info.sceneFps=60;
    SYSTEMTIME now{};GetLocalTime(&now);info.importedAt=Format(L"%04u-%02u-%02uT%02u:%02u:%02u",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    if(!Write(dir+L"\\still.bmp",still)||!Text(dir+L"\\wallpaper.ini",ToUtf8(SerializeWallpaperInfo(info))))return Error(animelogon::i18n::Tr("ui.import.native.36").c_str());
    if(progress)progress(1);Result result;result.ok=true;result.name=name;return result;
}
}
