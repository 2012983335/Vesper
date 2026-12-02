// A development-only x86 plugin. Its unique string proves a 32-bit plugin actually executed.
#include <windows.h>
#include <cwchar>
extern "C" __declspec(dllexport) void Initialize(void **data,void*) { *data=nullptr; }
extern "C" __declspec(dllexport) void Reload(void*,void*,double *maximum) { *maximum=100; }
extern "C" __declspec(dllexport) double Update(void*) { return 77.0; }
extern "C" __declspec(dllexport) LPCWSTR GetString(void*) {
    static wchar_t text[64];
    swprintf_s(text,L"X86_PLUGIN_OK %lu",GetTickCount()%10000);
    return text;
}
