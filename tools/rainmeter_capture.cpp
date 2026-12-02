// Loaded only by Vesper's private Rainmeter instance. Copies the rendered BGRA surface before desktop composition.
#include <windows.h>
#include <dwmapi.h>
#include "rainmeterframes.h"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <cstring>
namespace {
using Update = BOOL(WINAPI *)(HWND,HDC,const POINT*,const SIZE*,HDC,const POINT*,COLORREF,const BLENDFUNCTION*,DWORD);
Update original = nullptr;
std::wstring prefix;
std::mutex frameMutex;
struct Output {
    HANDLE mapping = nullptr, mutex = nullptr;
    void *view = nullptr;
    ~Output() {
        if (view) UnmapViewOfFile(view);
        if (mapping) CloseHandle(mapping);
        if (mutex) CloseHandle(mutex);
    }
    bool Open(HWND window) {
        // Keep Rainmeter's visibility/fade state intact while the original window stays off the desktop.
        const BOOL cloak=TRUE;
        if (FAILED(DwmSetWindowAttribute(window,DWMWA_CLOAK,&cloak,sizeof(cloak)))) return false;
        const auto name = rainmeter::frames::Name(prefix, window);
        mutex = CreateMutexW(nullptr, FALSE, (name + L".lock").c_str());
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                    static_cast<DWORD>(rainmeter::frames::kMappingBytes), (name + L".frame").c_str());
        if (mapping) view = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, rainmeter::frames::kMappingBytes);
        return mutex && view;
    }
};
std::map<HWND, std::unique_ptr<Output>> outputs;
void Publish(HWND window, const POINT *position, const SIZE *size, HDC source,
             const POINT *origin, const BLENDFUNCTION *blend) {
    if (!source || !size || size->cx <= 0 || size->cy <= 0 || prefix.empty()) return;
    const uint64_t bytes = uint64_t(size->cx) * size->cy * 4;
    if (bytes > rainmeter::frames::kCapacity) return;
    // A slow consumer drops a frame instead of blocking Rainmeter's drawing thread.
    std::unique_lock<std::mutex> guard(frameMutex, std::try_to_lock);
    if (!guard.owns_lock()) return;
    for (auto it = outputs.begin(); it != outputs.end();) {
        if (!IsWindow(it->first)) it = outputs.erase(it); else ++it;
    }
    auto found = outputs.find(window);
    if (found == outputs.end()) {
        if (outputs.size() >= 16) return;
        auto output = std::make_unique<Output>();
        if (!output->Open(window)) return;
        found = outputs.emplace(window, std::move(output)).first;
    }
    auto &output = *found->second;
    const DWORD acquired = WaitForSingleObject(output.mutex, 0);
    if (acquired != WAIT_OBJECT_0 && acquired != WAIT_ABANDONED) return;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), size->cx, -size->cy, 1, 32, BI_RGB};
    HDC copy = CreateCompatibleDC(source);
    void *pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(source, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (copy && bitmap) {
        HGDIOBJ previous = SelectObject(copy, bitmap);
        if (BitBlt(copy, 0, 0, size->cx, size->cy, source, origin ? origin->x : 0, origin ? origin->y : 0, SRCCOPY)) {
            auto *header = static_cast<rainmeter::frames::Header *>(output.view);
            const uint32_t sequence = header->sequence + 1;
            memcpy(header + 1, pixels, static_cast<size_t>(bytes));
            *header = {rainmeter::frames::kMagic, rainmeter::frames::kVersion,
                static_cast<uint32_t>(size->cx), static_cast<uint32_t>(size->cy), static_cast<uint32_t>(bytes),
                sequence, rainmeter::frames::WindowId(window), position ? position->x : 0,
                position ? position->y : 0, blend ? blend->SourceConstantAlpha : 255u};
        }
        SelectObject(copy, previous);
    }
    if (bitmap) DeleteObject(bitmap);
    if (copy) DeleteDC(copy);
    ReleaseMutex(output.mutex);
}
BOOL WINAPI CaptureUpdate(HWND window,HDC destination,const POINT *position,const SIZE *size,HDC source,
                          const POINT *origin,COLORREF key,const BLENDFUNCTION *blend,DWORD flags) {
    try { Publish(window, position, size, source, origin, blend); } catch (...) {
        // A bridge allocation failure must not break the original Rainmeter rendering call.
        OutputDebugStringW(L"VesperCapture: frame publication failed with an exception\n");
    }
    return original(window,destination,position,size,source,origin,key,blend,flags);
}
bool Attach() {
    auto module=reinterpret_cast<BYTE*>(GetModuleHandleW(L"Rainmeter.dll"));
    if(!module)return false;
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(module);
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(module+dos->e_lfanew);
    const auto imports=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if(!imports.VirtualAddress)return false;
    for(auto entry=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(module+imports.VirtualAddress);entry->Name;++entry) {
        if(!entry->OriginalFirstThunk)continue;
        auto names=reinterpret_cast<IMAGE_THUNK_DATA*>(module+entry->OriginalFirstThunk);
        auto addresses=reinterpret_cast<IMAGE_THUNK_DATA*>(module+entry->FirstThunk);
        for(;names->u1.AddressOfData;++names,++addresses) {
            if(IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))continue;
            auto name=reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(module+names->u1.AddressOfData);
            if(strcmp(reinterpret_cast<char*>(name->Name),"UpdateLayeredWindow"))continue;
            DWORD protection=0;
            if(!VirtualProtect(&addresses->u1.Function,sizeof(ULONG_PTR),PAGE_READWRITE,&protection))return false;
            original=reinterpret_cast<Update>(addresses->u1.Function);
            addresses->u1.Function=reinterpret_cast<ULONG_PTR>(&CaptureUpdate);
            DWORD ignored=0;VirtualProtect(&addresses->u1.Function,sizeof(ULONG_PTR),protection,&ignored);
            return true;
        }
    }
    return false;
}
}
extern "C" __declspec(dllexport) void Initialize(void **data,void *rm) {
    using ReadString=LPCWSTR(__stdcall *)(void*,LPCWSTR,LPCWSTR,BOOL);
    auto read=reinterpret_cast<ReadString>(GetProcAddress(GetModuleHandleW(L"Rainmeter.dll"),"RmReadString"));
    if(!read)return;
    prefix=read(rm,L"CapturePrefix",L"",TRUE);
    if(!rainmeter::frames::ValidPrefix(prefix)) { prefix.clear(); return; }
    if(!original) {
        // Pin outside DllMain. The import hook must survive measure reload/unload.
        HMODULE pinned=nullptr;
        if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                             reinterpret_cast<LPCWSTR>(&CaptureUpdate),&pinned)) Attach();
    }
    *data=nullptr;
}
extern "C" __declspec(dllexport) double Update(void*) { return original?1:0; }
extern "C" __declspec(dllexport) void Reload(void*,void*,double*) {}
