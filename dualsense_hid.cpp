// SirenMod - Read-only Windows HID reader for PlayStation DualSense / Edge / DualShock 4 (USB & BT).
#include "dualsense_hid.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
extern "C" {
#include <hidsdi.h>
}
#include <setupapi.h>

#include <atomic>
#include <cstring>
#include <vector>

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "setupapi.lib")

namespace sm::hidpad {

namespace {

constexpr USHORT kSonyVid = 0x054Cu;

PadKind classifySonyPid(USHORT pid) {
    if (pid == 0x0CE6u || pid == 0x0DF2u) return PadKind::DualSense; // DualSense, DualSense Edge
    if (pid == 0x05C4u || pid == 0x09CCu || pid == 0x0BA0u) return PadKind::DualShock4; // DS4 v1, v2, wireless
    return PadKind::None;
}

SHORT axisFromByte(uint8_t b, bool invert) {
    int v = static_cast<int>(b) - 128; // -128 .. +127
    if (invert) v = -v;
    int s = v * 256;
    if (s < -32768) s = -32768;
    if (s > 32767) s = 32767;
    return static_cast<SHORT>(s);
}

void decodeSonyButtons(uint8_t b0, uint8_t b1, VhPad* out) {
    WORD btn = 0;
    const uint8_t dpad = b0 & 0x0Fu;
    // Standard HID hat switch mapping: 0=N, 1=NE, 2=E, 3=SE, 4=S, 5=SW, 6=W, 7=NW, 8=neutral
    switch (dpad) {
        case 0: btn |= kPadDpadUp; break;
        case 1: btn |= kPadDpadUp | kPadDpadRight; break;
        case 2: btn |= kPadDpadRight; break;
        case 3: btn |= kPadDpadDown | kPadDpadRight; break;
        case 4: btn |= kPadDpadDown; break;
        case 5: btn |= kPadDpadDown | kPadDpadLeft; break;
        case 6: btn |= kPadDpadLeft; break;
        case 7: btn |= kPadDpadUp | kPadDpadLeft; break;
        default: break;
    }
    if (b0 & 0x10u) btn |= kPadX;     // Square
    if (b0 & 0x20u) btn |= kPadA;     // Cross
    if (b0 & 0x40u) btn |= kPadB;     // Circle
    if (b0 & 0x80u) btn |= kPadY;     // Triangle
    if (b1 & 0x01u) btn |= kPadLB;    // L1
    if (b1 & 0x02u) btn |= kPadRB;    // R1
    if (b1 & 0x10u) btn |= kPadBack;  // Share / Create
    if (b1 & 0x20u) btn |= kPadStart; // Options
    out->buttons = btn;
}

void decodeDualSenseLayout(const uint8_t* p, VhPad* out) {
    // DualSense USB (after reportId 0x01) and BT (after reportId 0x31 + 1 byte header):
    // p[0]=LX, p[1]=LY, p[2]=RX, p[3]=RY, p[4]=L2, p[5]=R2, p[7]=buttons0, p[8]=buttons1
    out->thumbLX = axisFromByte(p[0], false);
    out->thumbLY = axisFromByte(p[1], true); // up = positive (matches XInput)
    out->thumbRX = axisFromByte(p[2], false);
    out->thumbRY = axisFromByte(p[3], true);
    out->leftTrigger = p[4];
    out->rightTrigger = p[5];
    decodeSonyButtons(p[7], p[8], out);
}

void decodeDs4Layout(const uint8_t* p, VhPad* out) {
    // DS4 USB (after reportId 0x01) and BT (after reportId 0x11 + 2 bytes header):
    // p[0]=LX, p[1]=LY, p[2]=RX, p[3]=RY, p[4]=buttons0, p[5]=buttons1, p[7]=L2, p[8]=R2
    out->thumbLX = axisFromByte(p[0], false);
    out->thumbLY = axisFromByte(p[1], true);
    out->thumbRX = axisFromByte(p[2], false);
    out->thumbRY = axisFromByte(p[3], true);
    out->leftTrigger = p[7];
    out->rightTrigger = p[8];
    decodeSonyButtons(p[4], p[5], out);
}

std::atomic<bool> g_running{false};
std::atomic<bool> g_connected{false};
std::atomic<uint64_t> g_lastUpdateMs{0};
CRITICAL_SECTION g_lock;
bool g_lockInit = false;
VhPad g_state{};
HANDLE g_thread = nullptr;

struct OpenPad {
    HANDLE handle = INVALID_HANDLE_VALUE;
    PadKind kind = PadKind::None;
    size_t reportSize = 64;
    std::vector<uint8_t> buf;
    OVERLAPPED ov{};
    bool pending = false;
};

void closePad(OpenPad& d) {
    if (d.pending && d.handle != INVALID_HANDLE_VALUE) {
        CancelIo(d.handle);
        DWORD got = 0;
        GetOverlappedResult(d.handle, &d.ov, &got, TRUE);
    }
    if (d.ov.hEvent) CloseHandle(d.ov.hEvent);
    if (d.handle != INVALID_HANDLE_VALUE) CloseHandle(d.handle);
    d.ov = OVERLAPPED{};
    d.handle = INVALID_HANDLE_VALUE;
    d.pending = false;
}

void scanForPads(std::vector<OpenPad>& pads) {
    if (!pads.empty()) return;
    GUID hidGuid{};
    HidD_GetHidGuid(&hidGuid);
    HDEVINFO info = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE) return;

    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(info, nullptr, &hidGuid, i, &ifData); ++i) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(info, &ifData, nullptr, 0, &need, nullptr);
        if (need == 0 || need > 4096) continue;
        std::vector<uint8_t> detailBuf(need);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detailBuf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(info, &ifData, detail, need, nullptr, nullptr)) continue;

        HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        HIDD_ATTRIBUTES attr{};
        attr.Size = sizeof(attr);
        if (!HidD_GetAttributes(h, &attr) || attr.VendorID != kSonyVid) {
            CloseHandle(h);
            continue;
        }
        const PadKind kind = classifySonyPid(attr.ProductID);
        if (kind == PadKind::None) {
            CloseHandle(h);
            continue;
        }

        PHIDP_PREPARSED_DATA preparsed = nullptr;
        size_t repLen = 64;
        if (HidD_GetPreparsedData(h, &preparsed)) {
            HIDP_CAPS caps{};
            if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS && caps.InputReportByteLength >= 10) {
                repLen = caps.InputReportByteLength;
            }
            HidD_FreePreparsedData(preparsed);
        }

        OpenPad p{};
        p.handle = h;
        p.kind = kind;
        p.reportSize = repLen;
        p.buf.resize(repLen);
        p.ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        pads.push_back(std::move(p));
        logf("[SirenMod] hidpad: opened %s (PID=0x%04X, report=%u bytes, read-only)",
             kind == PadKind::DualSense ? "DualSense" : "DualShock 4",
             static_cast<unsigned>(attr.ProductID),
             static_cast<unsigned>(repLen));
        break; // one Sony pad is enough
    }
    SetupDiDestroyDeviceInfoList(info);
}

DWORD WINAPI readerThreadProc(LPVOID) {
    std::vector<OpenPad> pads;
    ULONGLONG nextScan = 0;

    while (g_running.load(std::memory_order_acquire)) {
        const ULONGLONG now = GetTickCount64();
        if (pads.empty() && now >= nextScan) {
            nextScan = now + 2000;
            scanForPads(pads);
            g_connected.store(!pads.empty(), std::memory_order_relaxed);
        }
        if (pads.empty()) {
            Sleep(50);
            continue;
        }

        OpenPad& d = pads[0];
        if (!d.pending) {
            ResetEvent(d.ov.hEvent);
            DWORD got = 0;
            BOOL ok = ReadFile(d.handle, d.buf.data(), static_cast<DWORD>(d.buf.size()), &got, &d.ov);
            if (ok) {
                VhPad parsed{};
                if (parseSonyReport(d.kind, d.reportSize, d.buf.data(), got, &parsed)) {
                    EnterCriticalSection(&g_lock);
                    g_state = parsed;
                    LeaveCriticalSection(&g_lock);
                    g_lastUpdateMs.store(GetTickCount64(), std::memory_order_relaxed);
                }
                continue;
            }
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                d.pending = true;
            } else {
                closePad(d);
                pads.clear();
                g_connected.store(false, std::memory_order_relaxed);
                nextScan = now + 1500;
                continue;
            }
        }

        const DWORD waitRes = WaitForSingleObject(d.ov.hEvent, 40);
        if (waitRes == WAIT_OBJECT_0) {
            DWORD got = 0;
            if (GetOverlappedResult(d.handle, &d.ov, &got, FALSE)) {
                d.pending = false;
                VhPad parsed{};
                if (parseSonyReport(d.kind, d.reportSize, d.buf.data(), got, &parsed)) {
                    EnterCriticalSection(&g_lock);
                    g_state = parsed;
                    LeaveCriticalSection(&g_lock);
                    g_lastUpdateMs.store(GetTickCount64(), std::memory_order_relaxed);
                }
            } else {
                d.pending = false;
                closePad(d);
                pads.clear();
                g_connected.store(false, std::memory_order_relaxed);
                nextScan = now + 1500;
            }
        }
    }

    for (auto& d : pads) closePad(d);
    pads.clear();
    g_connected.store(false, std::memory_order_relaxed);
    return 0;
}

}  // namespace

bool parseSonyReport(PadKind kind, size_t reportSize, const uint8_t* data, size_t len, VhPad* out) {
    if (!data || !out || len < 10) return false;
    *out = VhPad{};
    const uint8_t id = data[0];
    if (id == 0x01u) {
        if (kind == PadKind::DualSense && reportSize == 64 && len >= 11) {
            decodeDualSenseLayout(data + 1, out);
            return true;
        }
        decodeDs4Layout(data + 1, out);
        return true;
    }
    if (kind == PadKind::DualSense && id == 0x31u && len >= 12) {
        decodeDualSenseLayout(data + 2, out);
        return true;
    }
    if (kind == PadKind::DualShock4 && id == 0x11u && len >= 13) {
        decodeDs4Layout(data + 3, out);
        return true;
    }
    return false;
}

void start() {
    if (!g_lockInit) {
        InitializeCriticalSection(&g_lock);
        g_lockInit = true;
    }
    if (g_running.exchange(true)) return;
    g_thread = CreateThread(nullptr, 0, readerThreadProc, nullptr, 0, nullptr);
    if (!g_thread) {
        g_running.store(false);
    }
}

void stop() {
    if (!g_running.exchange(false)) return;
    if (g_thread) {
        WaitForSingleObject(g_thread, 800);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
}

bool getState(VhPad* out) {
    if (!out || !g_lockInit || !g_connected.load(std::memory_order_relaxed)) return false;
    const uint64_t age = GetTickCount64() - g_lastUpdateMs.load(std::memory_order_relaxed);
    if (age > 1500ull) return false;
    EnterCriticalSection(&g_lock);
    *out = g_state;
    LeaveCriticalSection(&g_lock);
    return true;
}

}  // namespace sm::hidpad
