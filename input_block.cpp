// SirenMod - Safe Win32 IAT keyboard filter for vodka.exe while the Roof Sirens menu is open.
#include "input_block.h"
#include "vh_api.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstring>

namespace sm::input_block {

namespace {

using GetAsyncKeyStateFn = SHORT(WINAPI*)(int);
using GetKeyStateFn      = SHORT(WINAPI*)(int);
using GetKeyboardStateFn = BOOL(WINAPI*)(PBYTE);

std::atomic<uint64_t> g_blockUntilMs{0};
std::atomic<int> g_customMenuVk{VK_F8};

GetAsyncKeyStateFn g_origGetAsyncKeyState = nullptr;
GetKeyStateFn      g_origGetKeyState      = nullptr;
GetKeyboardStateFn g_origGetKeyboardState = nullptr;

void** g_slotAsync = nullptr;
void** g_slotState = nullptr;
void** g_slotKbd   = nullptr;
bool g_installed = false;

bool isBlockingNow() {
    const uint64_t until = g_blockUntilMs.load(std::memory_order_relaxed);
    return until != 0 && GetTickCount64() < until;
}

SHORT WINAPI hookedGetAsyncKeyState(int vk) {
    if (isBlockingNow() && isBlockedKey(vk)) {
        return 0;
    }
    return g_origGetAsyncKeyState ? g_origGetAsyncKeyState(vk) : 0;
}

SHORT WINAPI hookedGetKeyState(int vk) {
    if (isBlockingNow() && isBlockedKey(vk)) {
        return 0;
    }
    return g_origGetKeyState ? g_origGetKeyState(vk) : 0;
}

BOOL WINAPI hookedGetKeyboardState(PBYTE lpKeyState) {
    BOOL ok = g_origGetKeyboardState ? g_origGetKeyboardState(lpKeyState) : FALSE;
    if (ok && lpKeyState && isBlockingNow()) {
        static const int kKeys[] = {
            VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,
            VK_RETURN, VK_BACK, VK_ESCAPE, VK_TAB, 'Q', VK_F8
        };
        for (int vk : kKeys) {
            lpKeyState[vk] = 0;
        }
        const int customVk = g_customMenuVk.load(std::memory_order_relaxed);
        if (customVk > 0 && customVk < 256) {
            lpKeyState[customVk] = 0;
        }
    }
    return ok;
}

bool patchSlot(void** slot, void* nextFn, void** outPrev) {
    DWORD oldProt = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
        return false;
    }
    *outPrev = *slot;
    *slot = nextFn;
    VirtualProtect(slot, sizeof(void*), oldProt, &oldProt);
    return true;
}

void restoreSlot(void** slot, void* expectedOurFn, void* origFn) {
    if (!slot || !origFn) return;
    if (*slot != expectedOurFn) return; // another plugin chained on top; leave intact
    DWORD oldProt = 0;
    if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
        *slot = origFn;
        VirtualProtect(slot, sizeof(void*), oldProt, &oldProt);
    }
}

}  // namespace

void setMenuKeyVk(int vk) {
    if (vk > 0 && vk < 256) {
        g_customMenuVk.store(vk, std::memory_order_relaxed);
    }
}

bool isBlockedKey(int vk) {
    const int customVk = g_customMenuVk.load(std::memory_order_relaxed);
    if (customVk > 0 && vk == customVk) return true;
    switch (vk) {
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_RETURN:
        case VK_BACK:
        case VK_ESCAPE:
        case VK_TAB:
        case 'Q':
        case VK_F8:
            return true;
        default:
            return false;
    }
}

void install() {
    if (g_installed) return;
    g_installed = true;

    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return;

    int hooked = 0;
    auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name; ++imp) {
        const char* dllName = reinterpret_cast<const char*>(base + imp->Name);
        if (_stricmp(dllName, "USER32.dll") != 0) continue;

        auto* origThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(
            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + imp->FirstThunk);

        for (; origThunk->u1.AddressOfData; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL64(origThunk->u1.Ordinal)) continue;
            auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            const char* fn = reinterpret_cast<const char*>(byName->Name);
            void** slot = reinterpret_cast<void**>(&iatThunk->u1.Function);

            if (std::strcmp(fn, "GetAsyncKeyState") == 0 && !g_slotAsync) {
                void* prev = nullptr;
                if (patchSlot(slot, reinterpret_cast<void*>(&hookedGetAsyncKeyState), &prev)) {
                    g_origGetAsyncKeyState = reinterpret_cast<GetAsyncKeyStateFn>(prev);
                    g_slotAsync = slot;
                    ++hooked;
                }
            } else if (std::strcmp(fn, "GetKeyState") == 0 && !g_slotState) {
                void* prev = nullptr;
                if (patchSlot(slot, reinterpret_cast<void*>(&hookedGetKeyState), &prev)) {
                    g_origGetKeyState = reinterpret_cast<GetKeyStateFn>(prev);
                    g_slotState = slot;
                    ++hooked;
                }
            } else if (std::strcmp(fn, "GetKeyboardState") == 0 && !g_slotKbd) {
                void* prev = nullptr;
                if (patchSlot(slot, reinterpret_cast<void*>(&hookedGetKeyboardState), &prev)) {
                    g_origGetKeyboardState = reinterpret_cast<GetKeyboardStateFn>(prev);
                    g_slotKbd = slot;
                    ++hooked;
                }
            }
        }
    }
    logf("[SirenMod] input_block: hooked %d USER32 keyboard import(s) on vodka.exe", hooked);
}

void remove() {
    g_blockUntilMs.store(0, std::memory_order_relaxed);
    restoreSlot(g_slotAsync, reinterpret_cast<void*>(&hookedGetAsyncKeyState),
                reinterpret_cast<void*>(g_origGetAsyncKeyState));
    restoreSlot(g_slotState, reinterpret_cast<void*>(&hookedGetKeyState),
                reinterpret_cast<void*>(g_origGetKeyState));
    restoreSlot(g_slotKbd, reinterpret_cast<void*>(&hookedGetKeyboardState),
                reinterpret_cast<void*>(g_origGetKeyboardState));
    g_slotAsync = g_slotState = g_slotKbd = nullptr;
    g_installed = false;
}

void setMenuBlocking(bool active) {
    if (active) {
        g_blockUntilMs.store(GetTickCount64() + 350ull, std::memory_order_relaxed);
    } else {
        g_blockUntilMs.store(0, std::memory_order_relaxed);
    }
}

}  // namespace sm::input_block
