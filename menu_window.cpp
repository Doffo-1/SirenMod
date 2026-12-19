// SirenMod - Translucent rounded Win32 popup menu window (VODKA 0.8.1 style, dedicated UI thread).
#include "menu_window.h"
#include "vh_api.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

namespace sm::popup {

namespace {

constexpr wchar_t kClassName[] = L"SirenModCompactPopup";
constexpr int kWidth = 448;
constexpr int kCornerR = 16;
constexpr int kPadX = 14;
constexpr int kHeaderH = 60;
constexpr int kTabAreaH = 42;
constexpr int kRowH = 30;
constexpr int kRowGap = 3;
constexpr int kFooterH = 42;
constexpr int kToastH = 30;

// Shared state between script fiber and dedicated UI thread.
std::mutex g_mu;
FrameData g_pendingData;
bool g_wantVisible = false;
bool g_dirty = false;
std::string g_lastQueuedSig;
std::atomic<bool> g_stop{false};
HANDLE g_wakeEvent = nullptr;
HANDLE g_thread = nullptr;

// UI-thread-only state.
HWND g_hwnd = nullptr;
HMODULE g_selfMod = nullptr;
bool g_classRegistered = false;
FrameData g_data;
HFONT g_fontTitle = nullptr;
HFONT g_fontBody = nullptr;
HFONT g_fontValue = nullptr;
HFONT g_fontSmall = nullptr;
HFONT g_fontBadge = nullptr;
int g_lastPx = -1, g_lastPy = -1, g_lastH = -1, g_lastAlpha = -1;
std::string g_lastSig;
bool g_loggedCreate = false;

std::string makeSig(const FrameData& d) {
    std::string s = d.title + "|" + d.subtitle + "|" + d.statusBadge + (d.statusOn ? "1" : "0") + "|" +
                    std::to_string(d.activeTab) + "|" + std::to_string(d.opacityPercent) + "|" +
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

int desiredHeight(const FrameData& d) {
    const int n = static_cast<int>(d.rows.size());
    const int rowsH = n > 0 ? (n * kRowH + (n - 1) * kRowGap) : 0;
    const int toastExtra = d.toast.empty() ? 0 : (kToastH + 6);
    return kHeaderH + kTabAreaH + rowsH + 10 + toastExtra + kFooterH;
}

int clampedOpacity(int pct) {
    if (pct < 40) return 40;
    if (pct > 100) return 100;
    return pct;
}

void ensureFonts() {
    if (!g_fontTitle) {
        g_fontTitle = CreateFontW(20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    if (!g_fontBody) {
        g_fontBody = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    if (!g_fontValue) {
        g_fontValue = CreateFontW(13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    if (!g_fontSmall) {
        g_fontSmall = CreateFontW(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    if (!g_fontBadge) {
        g_fontBadge = CreateFontW(11, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
}

void fillRectColor(HDC hdc, int x, int y, int w, int h, COLORREF col) {
    if (w <= 0 || h <= 0) return;
    RECT r{x, y, x + w, y + h};
    HBRUSH br = CreateSolidBrush(col);
    if (br) {
        FillRect(hdc, &r, br);
        DeleteObject(br);
    }
}

void fillRoundRect(HDC hdc, int x, int y, int w, int h, int radius, COLORREF fillCol, COLORREF borderCol, int borderW = 1) {
    if (w <= 0 || h <= 0) return;
    HBRUSH br = CreateSolidBrush(fillCol);
    HPEN pen = CreatePen(PS_SOLID, borderW > 0 ? borderW : 1, borderW > 0 ? borderCol : fillCol);
    if (br && pen) {
        HGDIOBJ oldBr = SelectObject(hdc, br);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        RoundRect(hdc, x, y, x + w, y + h, radius, radius);
        SelectObject(hdc, oldPen);
        SelectObject(hdc, oldBr);
    }
    if (pen) DeleteObject(pen);
    if (br) DeleteObject(br);
}

void drawUtf8Text(HDC hdc, const std::string& s, int x, int y, int w, int h, COLORREF col, UINT flags) {
    if (s.empty() || w <= 0 || h <= 0) return;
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

void pickValueColors(const std::string& val, bool selected, COLORREF* outText, COLORREF* outPillBg, COLORREF* outPillBorder) {
    if (val == "ON" || val.rfind("ON ", 0) == 0 || val == "FITTED" || val == "INSTALLED") {
        *outText = selected ? RGB(158, 255, 200) : RGB(102, 232, 162);
        *outPillBg = selected ? RGB(22, 68, 56) : RGB(18, 46, 38);
        *outPillBorder = selected ? RGB(82, 214, 148) : RGB(42, 118, 86);
    } else if (val == "OFF" || val.find("Muted") != std::string::npos || val == "OFF - Install") {
        *outText = selected ? RGB(214, 224, 240) : RGB(148, 162, 188);
        *outPillBg = selected ? RGB(36, 48, 72) : RGB(24, 30, 44);
        *outPillBorder = selected ? RGB(92, 114, 152) : RGB(48, 58, 80);
    } else if (val == "Police Only" || val == "PARTIAL (Rm)" || val == "Info" || val == "Press key...") {
        *outText = selected ? RGB(255, 222, 140) : RGB(244, 190, 92);
        *outPillBg = selected ? RGB(68, 52, 24) : RGB(46, 36, 18);
        *outPillBorder = selected ? RGB(214, 164, 70) : RGB(108, 84, 36);
    } else if (val == "Reset") {
        *outText = selected ? RGB(255, 180, 184) : RGB(238, 118, 126);
        *outPillBg = selected ? RGB(74, 30, 38) : RGB(48, 22, 28);
        *outPillBorder = selected ? RGB(222, 92, 102) : RGB(112, 46, 56);
    } else {
        *outText = selected ? RGB(176, 222, 255) : RGB(118, 188, 255);
        *outPillBg = selected ? RGB(24, 58, 116) : RGB(20, 34, 60);
        *outPillBorder = selected ? RGB(92, 162, 255) : RGB(46, 78, 128);
    }
}

void paint(HDC hdc, int w, int h) {
    if (!hdc || w <= 0 || h <= 0) return;
    ensureFonts();
    HDC mem = CreateCompatibleDC(hdc);
    if (!mem) return;
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!bmp) {
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    HGDIOBJ oldFont = SelectObject(mem, g_fontTitle);

    // Outer frosted dark slate card + crisp 1px VODKA-style hairline border
    fillRectColor(mem, 0, 0, w, h, RGB(12, 16, 24));
    fillRoundRect(mem, 0, 0, w, h, kCornerR, RGB(13, 18, 28), RGB(56, 70, 98), 1);

    // Subtle thin Police Red / Electric Blue accent bar at top
    fillRectColor(mem, kPadX, 1, (w - kPadX * 2) / 2, 3, RGB(235, 64, 72));
    fillRectColor(mem, kPadX + (w - kPadX * 2) / 2, 1, (w - kPadX * 2) - (w - kPadX * 2) / 2, 3, RGB(58, 142, 255));

    // Header
    SelectObject(mem, g_fontTitle);
    drawUtf8Text(mem, g_data.title, kPadX, 10, w - kPadX * 2 - 96, 26, RGB(246, 249, 255), DT_LEFT);

    // Status pill badge top-right
    if (!g_data.statusBadge.empty()) {
        const int bw = 88;
        const int bh = 22;
        const int bx = w - kPadX - bw;
        const int by = 13;
        const COLORREF pillBg = g_data.statusOn ? RGB(20, 66, 52) : RGB(28, 34, 48);
        const COLORREF pillBr = g_data.statusOn ? RGB(72, 212, 146) : RGB(72, 86, 114);
        const COLORREF pillTx = g_data.statusOn ? RGB(134, 248, 188) : RGB(172, 186, 210);
        fillRoundRect(mem, bx, by, bw, bh, 11, pillBg, pillBr, 1);
        SelectObject(mem, g_fontBadge);
        drawUtf8Text(mem, g_data.statusBadge, bx, by, bw, bh, pillTx, DT_CENTER);
    }

    SelectObject(mem, g_fontSmall);
    drawUtf8Text(mem, g_data.subtitle, kPadX, 36, w - kPadX * 2, 18, RGB(154, 174, 206), DT_LEFT);

    // Segmented pill tabs track (Simple | Advanced)
    const int trackX = kPadX;
    const int trackY = kHeaderH;
    const int trackW = w - kPadX * 2;
    const int trackH = 32;
    fillRoundRect(mem, trackX, trackY, trackW, trackH, 10, RGB(20, 26, 40), RGB(44, 56, 80), 1);

    const int halfW = (trackW - 6) / 2;
    const int tabY = trackY + 3;
    const int tabH = trackH - 6;
    if (g_data.activeTab == 0) {
        fillRoundRect(mem, trackX + 3, tabY, halfW, tabH, 8, RGB(40, 102, 224), RGB(104, 168, 255), 1);
    } else {
        fillRoundRect(mem, trackX + 3 + halfW, tabY, trackW - 6 - halfW, tabH, 8, RGB(40, 102, 224), RGB(104, 168, 255), 1);
    }
    SelectObject(mem, g_fontBody);
    drawUtf8Text(mem, g_data.tab0Label, trackX + 3, tabY, halfW, tabH,
                 g_data.activeTab == 0 ? RGB(255, 255, 255) : RGB(158, 176, 208), DT_CENTER);
    drawUtf8Text(mem, g_data.tab1Label, trackX + 3 + halfW, tabY, trackW - 6 - halfW, tabH,
                 g_data.activeTab == 1 ? RGB(255, 255, 255) : RGB(158, 176, 208), DT_CENTER);

    // Rows (rounded cards with clean value pills)
    int ry = kHeaderH + kTabAreaH;
    const int rowW = w - kPadX * 2;
    for (size_t i = 0; i < g_data.rows.size(); ++i) {
        const auto& row = g_data.rows[i];
        if (row.selected) {
            fillRoundRect(mem, kPadX, ry, rowW, kRowH, 9, RGB(31, 64, 130), RGB(92, 156, 255), 1);
            fillRoundRect(mem, kPadX + 4, ry + 7, 3, kRowH - 14, 3, RGB(122, 208, 255), RGB(122, 208, 255), 0);
        } else {
            const COLORREF bg = (i % 2 == 0) ? RGB(19, 25, 38) : RGB(15, 20, 32);
            fillRoundRect(mem, kPadX, ry, rowW, kRowH, 8, bg, RGB(30, 39, 58), 1);
        }

        // Value pill width measured loosely from string length for a crisp VODKA F10 look
        COLORREF valTx, pillBg, pillBr;
        pickValueColors(row.value, row.selected, &valTx, &pillBg, &pillBr);
        const int estPillW = std::clamp(static_cast<int>(row.value.size()) * 7 + 22, 52, 146);
        const int pillH = 20;
        const int pillX = kPadX + rowW - estPillW - 7;
        const int pillY = ry + (kRowH - pillH) / 2;

        SelectObject(mem, g_fontBody);
        drawUtf8Text(mem, row.label, kPadX + 14, ry, pillX - (kPadX + 20), kRowH,
                     row.selected ? RGB(255, 255, 255) : RGB(222, 231, 246), DT_LEFT);

        fillRoundRect(mem, pillX, pillY, estPillW, pillH, 10, pillBg, pillBr, 1);
        SelectObject(mem, g_fontValue);
        drawUtf8Text(mem, row.value, pillX, pillY, estPillW, pillH, valTx, DT_CENTER);

        ry += kRowH + kRowGap;
    }

    ry += 6;

    // Inline toast card
    if (!g_data.toast.empty()) {
        fillRoundRect(mem, kPadX, ry, rowW, kToastH, 8, RGB(20, 42, 78), RGB(76, 152, 255), 1);
        fillRoundRect(mem, kPadX + 4, ry + 6, 3, kToastH - 12, 3, RGB(108, 198, 255), RGB(108, 198, 255), 0);
        SelectObject(mem, g_fontSmall);
        drawUtf8Text(mem, g_data.toast, kPadX + 12, ry, rowW - 18, kToastH, RGB(238, 246, 255), DT_LEFT);
        ry += kToastH + 6;
    }

    // Subtle divider + footer keycap hints
    fillRectColor(mem, kPadX, ry + 2, rowW, 1, RGB(40, 52, 74));
    SelectObject(mem, g_fontSmall);
    drawUtf8Text(mem, g_data.footer1, kPadX, ry + 6, rowW, 16, RGB(144, 164, 198), DT_CENTER);
    drawUtf8Text(mem, g_data.footer2, kPadX, ry + 22, rowW, 16, RGB(116, 134, 166), DT_CENTER);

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

HMODULE getSelfModule() {
    if (!g_selfMod) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&wndProc), &g_selfMod);
    }
    return g_selfMod;
}

void ensureWindowOnUiThread() {
    HMODULE inst = getSelfModule();
    if (!g_classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = inst;
        wc.lpszClassName = kClassName;
        wc.hbrBackground = nullptr;
        if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            g_classRegistered = true;
        }
    }
    if (!g_hwnd && g_classRegistered) {
        const DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED;
        g_hwnd = CreateWindowExW(ex, kClassName, L"SirenMod", WS_POPUP,
                                 32, 64, kWidth, 340, nullptr, nullptr, inst, nullptr);
        if (g_hwnd && !g_loggedCreate) {
            g_loggedCreate = true;
            logf("[SirenMod] popup: created translucent rounded window on dedicated UI thread");
        }
    }
}

void destroyWindowOnUiThread() {
    g_lastSig.clear();
    g_lastPx = g_lastPy = g_lastH = g_lastAlpha = -1;
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = nullptr;
    }
    if (g_fontTitle) { DeleteObject(g_fontTitle); g_fontTitle = nullptr; }
    if (g_fontBody)  { DeleteObject(g_fontBody);  g_fontBody = nullptr; }
    if (g_fontValue) { DeleteObject(g_fontValue); g_fontValue = nullptr; }
    if (g_fontSmall) { DeleteObject(g_fontSmall); g_fontSmall = nullptr; }
    if (g_fontBadge) { DeleteObject(g_fontBadge); g_fontBadge = nullptr; }
    if (g_classRegistered) {
        UnregisterClassW(kClassName, getSelfModule());
        g_classRegistered = false;
    }
    g_loggedCreate = false;
}

HWND findForegroundGameWindow() {
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindow(fg) || IsIconic(fg)) return nullptr;
    if (fg == g_hwnd) return nullptr;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) return nullptr;
    RECT gr{};
    if (!GetWindowRect(fg, &gr)) return nullptr;
    if ((gr.right - gr.left) < 320 || (gr.bottom - gr.top) < 200) return nullptr;
    return fg;
}

void applyStateOnUiThread() {
    bool wantVis = false;
    bool dirty = false;
    FrameData next;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        wantVis = g_wantVisible;
        dirty = g_dirty;
        if (dirty) {
            next = g_pendingData;
            g_dirty = false;
        }
    }

    HWND gameFg = wantVis ? findForegroundGameWindow() : nullptr;
    if (!wantVis || !gameFg) {
        if (g_hwnd && IsWindowVisible(g_hwnd)) {
            ShowWindow(g_hwnd, SW_HIDE);
        }
        return;
    }

    if (dirty) {
        g_data = std::move(next);
    }
    ensureWindowOnUiThread();
    if (!g_hwnd) return;

    const int alpha = (clampedOpacity(g_data.opacityPercent) * 255) / 100;
    if (alpha != g_lastAlpha) {
        SetLayeredWindowAttributes(g_hwnd, 0, static_cast<BYTE>(alpha), LWA_ALPHA);
        g_lastAlpha = alpha;
    }

    RECT gr{};
    int px = 32, py = 64;
    if (GetWindowRect(gameFg, &gr)) {
        px = gr.left + 28;
        py = gr.top + 68;
    }
    const int h = desiredHeight(g_data);
    const std::string sig = makeSig(g_data);
    const bool visible = IsWindowVisible(g_hwnd) != FALSE;
    const bool resized = (!visible || h != g_lastH);
    const bool moved = (resized || px != g_lastPx || py != g_lastPy);
    const bool changed = (!visible || sig != g_lastSig);

    if (resized) {
        HRGN rgn = CreateRoundRectRgn(0, 0, kWidth + 1, h + 1, kCornerR, kCornerR);
        if (rgn) {
            // Ownership of rgn transfers to the OS on success.
            if (!SetWindowRgn(g_hwnd, rgn, TRUE)) {
                DeleteObject(rgn);
            }
        }
    }
    if (moved) {
        SetWindowPos(g_hwnd, HWND_TOPMOST, px, py, kWidth, h,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
        g_lastPx = px;
        g_lastPy = py;
        g_lastH = h;
    }
    if (changed) {
        g_lastSig = sig;
        InvalidateRect(g_hwnd, nullptr, FALSE);
        UpdateWindow(g_hwnd);
    }
}

DWORD WINAPI uiThreadProc(LPVOID) {
    while (!g_stop.load(std::memory_order_acquire)) {
        applyStateOnUiThread();

        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (g_stop.load(std::memory_order_acquire)) break;
        if (g_wakeEvent) {
            MsgWaitForMultipleObjects(1, &g_wakeEvent, FALSE, 250, QS_ALLINPUT);
        } else {
            Sleep(16);
        }
    }
    destroyWindowOnUiThread();
    return 0;
}

void ensureThreadStarted() {
    if (g_thread) return;
    if (!g_wakeEvent) {
        g_wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    g_stop.store(false, std::memory_order_release);
    g_thread = CreateThread(nullptr, 0, uiThreadProc, nullptr, 0, nullptr);
}

}  // namespace

void show(const FrameData& data) {
    const std::string sig = makeSig(data);
    bool wake = false;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_wantVisible || sig != g_lastQueuedSig) {
            g_pendingData = data;
            g_lastQueuedSig = sig;
            g_wantVisible = true;
            g_dirty = true;
            wake = true;
        }
    }
    ensureThreadStarted();
    if (wake && g_wakeEvent) SetEvent(g_wakeEvent);
}

void hide() {
    bool wake = false;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_wantVisible) {
            g_wantVisible = false;
            g_lastQueuedSig.clear();
            wake = true;
        }
    }
    if (wake && g_wakeEvent) SetEvent(g_wakeEvent);
}

void destroy() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_wantVisible = false;
        g_dirty = false;
        g_lastQueuedSig.clear();
    }
    g_stop.store(true, std::memory_order_release);
    if (g_wakeEvent) SetEvent(g_wakeEvent);
    if (g_thread) {
        WaitForSingleObject(g_thread, 1500);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
    if (g_wakeEvent) {
        CloseHandle(g_wakeEvent);
        g_wakeEvent = nullptr;
    }
}

}  // namespace sm::popup
