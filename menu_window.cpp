// SirenMod - Compact non-activating Win32 popup menu window (no fullscreen overlay).
#include "menu_window.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>

namespace sm::popup {

namespace {

constexpr wchar_t kClassName[] = L"SirenModCompactPopup";
constexpr int kWidth = 460;
constexpr int kHeaderH = 62;
constexpr int kTabH = 30;
constexpr int kRowH = 27;
constexpr int kFooterH = 38;
constexpr int kToastH = 26;

HWND g_hwnd = nullptr;
bool g_classRegistered = false;
FrameData g_data;
HFONT g_fontTitle = nullptr;
HFONT g_fontBody = nullptr;
HFONT g_fontSmall = nullptr;
int g_lastPx = -1, g_lastPy = -1, g_lastH = -1;
std::string g_lastSig;

std::string makeSig(const FrameData& d) {
    std::string s = d.title + "|" + d.subtitle + "|" + std::to_string(d.activeTab) + "|" +
                    d.tab0Label + "|" + d.tab1Label + "|" + d.footer1 + "|" + d.footer2 + "|" + d.toast + "|";
    for (const auto& r : d.rows) {
        s += r.label;
        s += ':';
        s += r.value;
        s += (r.selected ? '*' : '.');
        s += ';';
    }
    return s;
}

int desiredHeight() {
    const int n = static_cast<int>(g_data.rows.size());
    const int toastExtra = g_data.toast.empty() ? 0 : kToastH;
    return kHeaderH + kTabH + n * kRowH + toastExtra + kFooterH;
}

void ensureFonts() {
    if (!g_fontTitle) {
        g_fontTitle = CreateFontW(19, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    if (!g_fontBody) {
        g_fontBody = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    if (!g_fontSmall) {
        g_fontSmall = CreateFontW(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
}

void fillRectColor(HDC hdc, int x, int y, int w, int h, COLORREF col) {
    RECT r{x, y, x + w, y + h};
    HBRUSH br = CreateSolidBrush(col);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

void drawUtf8Text(HDC hdc, const std::string& s, int x, int y, int w, int h, COLORREF col, UINT flags) {
    if (s.empty()) return;
    const int srcLen = static_cast<int>(s.size());
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), srcLen, nullptr, 0);
    if (wlen <= 0) return;
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), srcLen, ws.data(), wlen);
    SetTextColor(hdc, col);
    SetBkMode(hdc, TRANSPARENT);
    RECT r{x, y, x + w, y + h};
    DrawTextW(hdc, ws.c_str(), wlen, &r, flags | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}

void paint(HDC hdc, int w, int h) {
    ensureFonts();
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    HGDIOBJ oldFont = SelectObject(mem, g_fontTitle);

    // Background
    fillRectColor(mem, 0, 0, w, h, RGB(10, 15, 28));
    // Police Red / Blue top bar
    fillRectColor(mem, 0, 0, w / 2, 5, RGB(230, 40, 40));
    fillRectColor(mem, w / 2, 0, w - w / 2, 5, RGB(30, 107, 255));
    // Header
    fillRectColor(mem, 0, 5, w, kHeaderH - 5, RGB(14, 22, 42));
    SelectObject(mem, g_fontTitle);
    drawUtf8Text(mem, g_data.title, 12, 8, w - 24, 26, RGB(255, 255, 255), DT_LEFT);
    SelectObject(mem, g_fontSmall);
    drawUtf8Text(mem, g_data.subtitle, 12, 34, w - 24, 22, RGB(165, 190, 230), DT_LEFT);

    // Tabs
    const int ty = kHeaderH;
    fillRectColor(mem, 0, ty, w / 2, kTabH, g_data.activeTab == 0 ? RGB(30, 75, 168) : RGB(12, 19, 34));
    fillRectColor(mem, w / 2, ty, w - w / 2, kTabH, g_data.activeTab == 1 ? RGB(30, 75, 168) : RGB(12, 19, 34));
    SelectObject(mem, g_fontBody);
    drawUtf8Text(mem, g_data.tab0Label, 0, ty, w / 2, kTabH,
                 g_data.activeTab == 0 ? RGB(255, 255, 255) : RGB(155, 176, 212), DT_CENTER);
    drawUtf8Text(mem, g_data.tab1Label, w / 2, ty, w - w / 2, kTabH,
                 g_data.activeTab == 1 ? RGB(255, 255, 255) : RGB(155, 176, 212), DT_CENTER);

    // Rows
    int ry = ty + kTabH;
    for (size_t i = 0; i < g_data.rows.size(); ++i) {
        const auto& row = g_data.rows[i];
        COLORREF bg = row.selected ? RGB(38, 89, 194) : ((i % 2 == 0) ? RGB(13, 20, 36) : RGB(17, 25, 45));
        fillRectColor(mem, 0, ry, w, kRowH, bg);
        if (row.selected) {
            fillRectColor(mem, 0, ry, 4, kRowH, RGB(255, 210, 74));
        }
        SelectObject(mem, g_fontBody);
        drawUtf8Text(mem, row.label, 12, ry, w - 150, kRowH,
                     row.selected ? RGB(255, 255, 255) : RGB(220, 230, 247), DT_LEFT);
        drawUtf8Text(mem, row.value, w - 142, ry, 130, kRowH,
                     row.selected ? RGB(255, 227, 133) : RGB(127, 179, 255), DT_RIGHT);
        ry += kRowH;
    }

    // Inline toast
    if (!g_data.toast.empty()) {
        fillRectColor(mem, 0, ry, w, kToastH, RGB(18, 36, 70));
        fillRectColor(mem, 0, ry, 4, kToastH, RGB(65, 155, 255));
        SelectObject(mem, g_fontSmall);
        drawUtf8Text(mem, g_data.toast, 10, ry, w - 18, kToastH, RGB(240, 247, 255), DT_LEFT);
        ry += kToastH;
    }

    // Footer
    fillRectColor(mem, 0, ry, w, kFooterH, RGB(9, 14, 26));
    SelectObject(mem, g_fontSmall);
    drawUtf8Text(mem, g_data.footer1, 10, ry + 2, w - 20, 17, RGB(139, 164, 204), DT_LEFT);
    drawUtf8Text(mem, g_data.footer2, 10, ry + 19, w - 20, 17, RGB(139, 164, 204), DT_LEFT);

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldFont);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT r{};
            GetClientRect(hwnd, &r);
            paint(hdc, r.right - r.left, r.bottom - r.top);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

void ensureWindow() {
    if (!g_classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        wc.hbrBackground = nullptr;
        RegisterClassExW(&wc);
        g_classRegistered = true;
    }
    if (!g_hwnd) {
        const DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        g_hwnd = CreateWindowExW(ex, kClassName, L"SirenMod", WS_POPUP,
                                 32, 64, kWidth, 300, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
    }
}

void pumpMessages() {
    MSG msg{};
    while (g_hwnd && PeekMessageW(&msg, g_hwnd, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

bool isGameWindowForeground() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

}  // namespace

void show(const FrameData& data) {
    if (!isGameWindowForeground()) {
        hide();
        return;
    }
    g_data = data;
    ensureWindow();
    if (!g_hwnd) return;

    // Position top-left of the game window without stealing focus or covering the screen
    int px = 32, py = 64;
    HWND fg = GetForegroundWindow();
    if (fg) {
        RECT gr{};
        if (GetWindowRect(fg, &gr)) {
            px = gr.left + 28;
            py = gr.top + 68;
        }
    }
    const int h = desiredHeight();
    const std::string sig = makeSig(data);
    const bool visible = IsWindowVisible(g_hwnd) != FALSE;
    const bool moved = (!visible || px != g_lastPx || py != g_lastPy || h != g_lastH);
    const bool changed = (!visible || sig != g_lastSig);

    if (moved) {
        SetWindowPos(g_hwnd, HWND_TOPMOST, px, py, kWidth, h,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_lastPx = px;
        g_lastPy = py;
        g_lastH = h;
    }
    if (changed) {
        g_lastSig = sig;
        InvalidateRect(g_hwnd, nullptr, FALSE);
        UpdateWindow(g_hwnd);
    }
    pumpMessages();
}

void hide() {
    if (g_hwnd && IsWindowVisible(g_hwnd)) {
        ShowWindow(g_hwnd, SW_HIDE);
        pumpMessages();
    }
}

void destroy() {
    g_lastSig.clear();
    g_lastPx = g_lastPy = g_lastH = -1;
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = nullptr;
    }
    if (g_fontTitle) { DeleteObject(g_fontTitle); g_fontTitle = nullptr; }
    if (g_fontBody)  { DeleteObject(g_fontBody);  g_fontBody = nullptr; }
    if (g_fontSmall) { DeleteObject(g_fontSmall); g_fontSmall = nullptr; }
    if (g_classRegistered) {
        UnregisterClassW(kClassName, GetModuleHandleW(nullptr));
        g_classRegistered = false;
    }
}

}  // namespace sm::popup
