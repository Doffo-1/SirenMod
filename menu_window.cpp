// SirenMod - Compact non-activating Win32 popup menu window (dedicated UI thread).
// Keeps all HWND creation, painting, and message pumping off GTA VI's script fiber,
// and avoids ViceHook 0.3.2's fullscreen 1920x1080 layered overlay window.
#include "menu_window.h"
#include "vh_api.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstring>
#include <mutex>

namespace sm::popup {

namespace {

constexpr wchar_t kClassName[] = L"SirenModCompactPopup";
constexpr int kWidth = 460;
constexpr int kHeaderH = 62;
constexpr int kTabH = 30;
constexpr int kRowH = 27;
constexpr int kFooterH = 38;
constexpr int kToastH = 26;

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
HFONT g_fontSmall = nullptr;
int g_lastPx = -1, g_lastPy = -1, g_lastH = -1;
std::string g_lastSig;
bool g_loggedCreate = false;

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

int desiredHeight(const FrameData& d) {
    const int n = static_cast<int>(d.rows.size());
    const int toastExtra = d.toast.empty() ? 0 : kToastH;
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
    if (w <= 0 || h <= 0) return;
    RECT r{x, y, x + w, y + h};
    HBRUSH br = CreateSolidBrush(col);
    if (br) {
        FillRect(hdc, &r, br);
        DeleteObject(br);
    }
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
        const DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        g_hwnd = CreateWindowExW(ex, kClassName, L"SirenMod", WS_POPUP,
                                 32, 64, kWidth, 300, nullptr, nullptr, inst, nullptr);
        if (g_hwnd && !g_loggedCreate) {
            g_loggedCreate = true;
            logf("[SirenMod] popup: created window on dedicated UI thread");
        }
    }
}

void destroyWindowOnUiThread() {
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

    RECT gr{};
    int px = 32, py = 64;
    if (GetWindowRect(gameFg, &gr)) {
        px = gr.left + 28;
        py = gr.top + 68;
    }
    const int h = desiredHeight(g_data);
    const std::string sig = makeSig(g_data);
    const bool visible = IsWindowVisible(g_hwnd) != FALSE;
    const bool moved = (!visible || px != g_lastPx || py != g_lastPy || h != g_lastH);
    const bool changed = (!visible || sig != g_lastSig);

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
