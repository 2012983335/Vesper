// Preview original Rainmeter skins using the bundled engine and shared BGRA frames.
#include "rainmeterruntime.h"
#include "rainmetersession.h"
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#include <iostream>
#include <vector>
#include <algorithm>
struct Preview {
    rainmeter::Runtime runtime;
    rainmeter::Frame frame;
    HWND source = nullptr;
    std::wstring config,variant;
    unsigned ticks = 0;
    unsigned limit = 0;
};
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    auto *preview = reinterpret_cast<Preview *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        preview = static_cast<Preview *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(preview));
    }
    if (!preview) return DefWindowProcW(window, message, wp, lp);
    if (message == WM_TIMER) {
        if (!preview->runtime.Running()) { DestroyWindow(window); return 0; }
        if (!IsWindow(preview->source)) preview->source=preview->runtime.SkinWindow(preview->config,preview->variant);
        if (preview->source) {
            if (preview->runtime.ReadFrame(preview->source, &preview->frame)) InvalidateRect(window, nullptr, FALSE);
        }
        if (preview->limit && ++preview->ticks >= preview->limit) DestroyWindow(window);
        return 0;
    }
    if ((message == WM_MOUSEMOVE || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP ||
         message == WM_LBUTTONDBLCLK || message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) &&
        preview->source && !preview->frame.bgra.empty()) {
        RECT client{}; GetClientRect(window, &client);
        const auto &frame = preview->frame;
        const double scale = std::min({1.0,double(client.right) / frame.width, double(client.bottom) / frame.height});
        if (scale <= 0) return 0;
        const int left = (client.right - static_cast<int>(frame.width * scale)) / 2;
        const int top = (client.bottom - static_cast<int>(frame.height * scale)) / 2;
        const int x = static_cast<int>((GET_X_LPARAM(lp) - left) / scale);
        const int y = static_cast<int>((GET_Y_LPARAM(lp) - top) / scale);
        if (x >= 0 && y >= 0 && x < static_cast<int>(frame.width) && y < static_cast<int>(frame.height))
            PostMessageW(preview->source, message, wp, MAKELPARAM(x, y));
        return 0;
    }
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        RECT client{}; GetClientRect(window, &client);
        HBRUSH background = CreateSolidBrush(RGB(38, 39, 42));
        FillRect(dc, &client, background); DeleteObject(background);
        const auto &frame = preview->frame;
        if (!frame.bgra.empty()) {
            BITMAPINFO info{};
            info.bmiHeader = {sizeof(BITMAPINFOHEADER), static_cast<LONG>(frame.width), -static_cast<LONG>(frame.height), 1, 32, BI_RGB};
            HDC source = CreateCompatibleDC(dc);
            void *pixels = nullptr;
            HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            if (bitmap && source) {
                memcpy(pixels, frame.bgra.data(), frame.bgra.size());
                auto previous = SelectObject(source, bitmap);
                const double scale = std::min({1.0,double(client.right) / frame.width, double(client.bottom) / frame.height});
                const int width = static_cast<int>(frame.width * scale), height = static_cast<int>(frame.height * scale);
                AlphaBlend(dc, (client.right-width)/2, (client.bottom-height)/2, width, height,
                    source, 0, 0, frame.width, frame.height, {AC_SRC_OVER, 0, static_cast<BYTE>(frame.opacity), AC_SRC_ALPHA});
                SelectObject(source, previous);
            }
            if (bitmap) DeleteObject(bitmap);
            if (source) DeleteDC(source);
        }
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_DESTROY) { KillTimer(window, 1); preview->runtime.Stop(); PostQuitMessage(0); return 0; }
    return DefWindowProcW(window, message, wp, lp);
}
int wmain(int argc, wchar_t **argv) {
    const bool originalSkin = argc >= 2 && std::wstring(argv[1]) == L"--skin";
    if ((originalSkin && argc != 6 && argc != 7) || (!originalSkin && argc != 5 && argc != 6)) {
        std::wcerr << L"Usage: rainmeter_preview engine settings config variant [timer-ticks]\n";
        return 2;
    }
    Preview preview;
    std::wstring error;
    rainmeter::PreparedSkin prepared;
    if (originalSkin) {
        if (!rainmeter::PrepareSkin(argv[2], argv[3], argv[4], argv[5], &prepared, &error)) {
            MessageBoxW(nullptr, error.c_str(), L"Vesper", MB_OK | MB_ICONERROR); return 1;
        }
        if (argc == 7) preview.limit = wcstoul(argv[6], nullptr, 10);
    } else {
        prepared = {argv[1], argv[2], argv[3], argv[4]};
        if (argc == 6) preview.limit = wcstoul(argv[5], nullptr, 10);
    }
    if (!preview.runtime.Start(prepared.engine, prepared.settings, &error)) {
        MessageBoxW(nullptr, error.c_str(), L"Vesper", MB_OK | MB_ICONERROR); return 1;
    }
    if (!preview.runtime.Command(L"[!ActivateConfig \"" + prepared.config + L"\" \"" + prepared.variant + L"\"]")) return 3;
    preview.config=prepared.config;preview.variant=prepared.variant;
    WNDCLASSW wc{};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WindowProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"VesperRainmeterPreview";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 4;
    HWND window = CreateWindowW(wc.lpszClassName, L"Vesper - Rainmeter live preview", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 820, 640, nullptr, nullptr, wc.hInstance, &preview);
    if (!window) return 4;
    ShowWindow(window, SW_SHOWNORMAL);
    SetTimer(window, 1, 33, nullptr);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
    std::cout << "Last shared frame sequence " << preview.frame.sequence << "\n";
    return preview.frame.bgra.empty() ? 5 : 0;
}
