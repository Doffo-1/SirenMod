// SirenMod - Zero-dependency dynamic ViceHook API wrapper & GTA VI 1.0.2.1 natives.
// Compatible with ViceHook 0.3.2 (mods/ViceHook.dll) and newer ViceHook / VISE bridges.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace sm {

#pragma pack(push, 1)
struct Entity {
    uint64_t a = 0;
    uint64_t b = 0;
    bool valid() const { return a != 0 || b != 0; }
    bool operator==(const Entity& o) const { return a == o.a && b == o.b; }
    bool operator!=(const Entity& o) const { return !(*this == o); }
};
using Ped = Entity;
using Vehicle = Entity;
using Object = Entity;

struct Vector3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

struct VhPad {
    WORD buttons = 0;
    BYTE leftTrigger = 0;
    BYTE rightTrigger = 0;
    SHORT thumbLX = 0;
    SHORT thumbLY = 0;
    SHORT thumbRX = 0;
    SHORT thumbRY = 0;
};
#pragma pack(pop)

static_assert(sizeof(Entity) == 16, "Entity must be 2 VM cells (16 bytes)");
static_assert(sizeof(Vector3) == 16, "Vector3 must be 2 VM cells (16 bytes)");
static_assert(sizeof(VhPad) == 12, "VhPad must be 12 bytes");

using KeyboardHandler = void (*)(DWORD key, WORD repeats, BYTE scanCode, BOOL isExtended,
                                 BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow);

// XInput / VhPad button bits (matches winuser/xinput.h)
constexpr WORD kPadDpadUp    = 0x0001;
constexpr WORD kPadDpadDown  = 0x0002;
constexpr WORD kPadDpadLeft  = 0x0004;
constexpr WORD kPadDpadRight = 0x0008;
constexpr WORD kPadStart     = 0x0010;
constexpr WORD kPadBack      = 0x0020;
constexpr WORD kPadLB        = 0x0100;
constexpr WORD kPadRB        = 0x0200;
constexpr WORD kPadA         = 0x1000;
constexpr WORD kPadB         = 0x2000;
constexpr WORD kPadX         = 0x4000;
constexpr WORD kPadY         = 0x8000;

struct ViceHookApi {
    HMODULE mod = nullptr;

    // Core 0.3.2 exports (all required except optional helpers)
    void (*scriptRegister)(HMODULE, void (*)()) = nullptr;
    void (*scriptUnregister)(HMODULE) = nullptr;
    void (*scriptWait)(DWORD) = nullptr;
    void (*nativeInit)(uint64_t) = nullptr;
    void (*nativePush64)(uint64_t) = nullptr;
    uint64_t* (*nativeCall)() = nullptr;
    BOOL (*nativeExists)(uint64_t) = nullptr;
    void (*keyboardHandlerRegister)(KeyboardHandler) = nullptr;
    void (*keyboardHandlerUnregister)(KeyboardHandler) = nullptr;
    BOOL (*getPadState)(VhPad*) = nullptr;
    void (*drawRect)(float, float, float, float, uint32_t) = nullptr;
    void (*drawText)(const char*, float, float, float, uint32_t, int) = nullptr;
    void (*showNotification)(const char*) = nullptr;
    void (*logLine)(const char*) = nullptr;
    void (*blockGameInput)() = nullptr;
    void* (*getGameBase)() = nullptr;
    uint32_t (*getGameVersion)() = nullptr;
    uint32_t (*getHookVersion)() = nullptr;

    // Optional newer ViceHook / VISE compat exports (spawnObject is in 0.3.2 too!)
    BOOL (*spawnObject)(uint64_t, Vector3, Object*) = nullptr;
    int (*getVehicleParts)(Vehicle, uint32_t*, int) = nullptr;
    BOOL (*addVehiclePart)(Vehicle, uint32_t) = nullptr;
    BOOL (*removeVehiclePart)(Vehicle, uint32_t) = nullptr;
    float (*getTextWidth)(const char*, float) = nullptr;

    bool load() {
        mod = GetModuleHandleA("ViceHook.dll");
        if (!mod) {
            return false;
        }
        auto bind = [this](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(mod, name));
        };
        bind(scriptRegister, "scriptRegister");
        bind(scriptUnregister, "scriptUnregister");
        bind(scriptWait, "scriptWait");
        bind(nativeInit, "nativeInit");
        bind(nativePush64, "nativePush64");
        bind(nativeCall, "nativeCall");
        bind(nativeExists, "nativeExists");
        bind(keyboardHandlerRegister, "keyboardHandlerRegister");
        bind(keyboardHandlerUnregister, "keyboardHandlerUnregister");
        bind(getPadState, "getPadState");
        bind(drawRect, "drawRect");
        bind(drawText, "drawText");
        bind(showNotification, "showNotification");
        bind(logLine, "logLine");
        bind(blockGameInput, "blockGameInput");
        bind(getGameBase, "getGameBase");
        bind(getGameVersion, "getGameVersion");
        bind(getHookVersion, "getHookVersion");

        bind(spawnObject, "spawnObject");
        bind(getVehicleParts, "getVehicleParts");
        bind(addVehiclePart, "addVehiclePart");
        bind(removeVehiclePart, "removeVehiclePart");
        bind(getTextWidth, "getTextWidth");

        return scriptRegister && scriptUnregister && scriptWait &&
               nativeInit && nativePush64 && nativeCall && nativeExists;
    }
};

extern ViceHookApi g_vh;

template <typename T>
inline void pushArg(const T& v) {
    static_assert(sizeof(T) <= 16, "Native argument must be 1 or 2 VM cells");
    if constexpr (std::is_same_v<T, bool>) {
        g_vh.nativePush64(v ? 1ull : 0ull);
    } else if constexpr (sizeof(T) <= 8) {
        uint64_t cell = 0;
        std::memcpy(&cell, &v, sizeof(T));
        g_vh.nativePush64(cell);
    } else {
        uint64_t cells[2] = {0, 0};
        std::memcpy(cells, &v, sizeof(T));
        g_vh.nativePush64(cells[0]);
        g_vh.nativePush64(cells[1]);
    }
}

template <typename R, typename... Args>
inline R invoke(uint64_t hash, Args... args) {
    g_vh.nativeInit(hash);
    (pushArg(args), ...);
    uint64_t* ret = g_vh.nativeCall();
    if constexpr (!std::is_void_v<R>) {
        R out{};
        if (ret) {
            if constexpr (std::is_same_v<R, bool>) {
                out = (ret[0] & 0xFFull) != 0;
            } else {
                std::memcpy(&out, ret, sizeof(R));
            }
        }
        return out;
    }
}

inline void logf(const char* fmt, ...) {
    if (!g_vh.logLine) return;
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_vh.logLine(buf);
}

// Verified GTA VI Xbox Series 1.0.2.1 native hashes
namespace natives {
    // Player / Ped
    constexpr uint64_t PLAYER_PED_ID                      = 0x6471F11FF69D8A77ull; // -> h
    constexpr uint64_t GET_VEHICLE_PED_IS_USING           = 0xE5D157829F6B52FEull; // h,b -> h
    constexpr uint64_t GET_PED_NEARBY_VEHICLES            = 0x05DEF27D30079634ull; // h,buf* -> void

    // Entity
    constexpr uint64_t DOES_ENTITY_EXIST                  = 0xD1F0E9882BD42914ull; // h -> b
    constexpr uint64_t IS_ENTITY_A_VEHICLE                = 0xA03313B33C26950Bull; // h -> b
    constexpr uint64_t IS_ENTITY_A_MISSION_ENTITY         = 0xB24B442EEC7E6F09ull; // h -> b
    constexpr uint64_t GET_ENTITY_COORDS                  = 0x6C660BB25792A0F9ull; // h,b -> v3
    constexpr uint64_t GET_ENTITY_FORWARD_VECTOR          = 0xA44F6468DBED263Full; // h -> v3
    constexpr uint64_t GET_ENTITY_SPEED                   = 0x5ACC207E04945AEFull; // h -> f32
    constexpr uint64_t GET_ENTITY_MODEL                   = 0x6DEF2C9A2589560Cull; // h -> u64 (MM3-64)
    constexpr uint64_t GET_OFFSET_FROM_ENTITY_IN_WORLD    = 0x4F1ED7B7E7660CD7ull; // h,v3 -> v3

    // Misc / Graphics
    // NOTE: GET_MODEL_DIMENSIONS (0x2FAB58182347222A) intentionally omitted:
    //       it faulted with 0xC0000005 under ViceHook 0.3.2 on build 1.0.2.1.
    constexpr uint64_t DRAW_LIGHT_WITH_RANGE              = 0xF206D80B2D261FB3ull; // v3,i32,i32,i32,f32,f32 -> void

    // Vehicle
    constexpr uint64_t GET_PED_IN_VEHICLE_SEAT            = 0x8F49AC9944BF22DDull; // h,i32 -> h
    constexpr uint64_t IS_VEHICLE_SIREN_ON                = 0x2BD8340A7E0612F6ull; // h -> b
    constexpr uint64_t IS_VEHICLE_SIREN_AUDIO_ON          = 0xC32047AEEAF9E21Bull; // h -> b
    constexpr uint64_t SET_VEHICLE_SIREN                  = 0xBF8DB1700AE93DC1ull; // h,b -> void
    constexpr uint64_t SET_VEHICLE_HAS_MUTED_SIRENS       = 0xA8F21F3C1960BF50ull; // h,b -> void
    constexpr uint64_t SET_VEHICLE_FULLBEAM               = 0x9408EC238C9C66B2ull; // h,b -> void
    constexpr uint64_t SET_VEHICLE_INDICATOR_LIGHTS       = 0x1561A233A564614Aull; // h,i32(0=R,1=L),b -> void
    constexpr uint64_t SET_VEHICLE_ALL_LIGHTS_ON_HAZARDS  = 0x330984446DA4D737ull; // h,b -> void
    constexpr uint64_t DOES_VEHICLE_HAVE_ROOF             = 0x1D786AA96BCE2FAFull; // h -> b
    constexpr uint64_t SET_VEHICLE_SPECIAL_LIGHTS         = 0x1B9107B9A2DDFF65ull; // h,b -> void
    constexpr uint64_t SET_VEHICLE_EMERGENCY_SIREN_STATE  = 0x23E82748BCEE97B8ull; // h,i32,i32,i32 -> void
    constexpr uint64_t ADD_MOD_ITEM_TO_VEHICLE            = 0xF8D9720AB9633C40ull; // h,u32,b -> void
    constexpr uint64_t REMOVE_MOD_ITEM_FROM_VEHICLE       = 0xBAF45734DD937C4Eull; // h,u32 -> void
    constexpr uint64_t IS_MOD_INSTALLED_ON_VEHICLE        = 0x2A3EF9B7C56C783Aull; // h,u32 -> b
    constexpr uint64_t GET_VEHICLE_MOD_ITEM_SLOT          = 0xAC7E989CA0303B7Aull; // u32 -> u32

    // Audio / Radio (verified GTA VI 1.0.2.1)
    constexpr uint64_t GET_LOCAL_PLAYER_RADIO_IS_ON       = 0x5B3F2FC4B516FABCull; // -> b
    constexpr uint64_t GET_PLAYER_RADIO_STATION_INDEX     = 0x3F95236C1750883Bull; // -> i32 (0xFF=OFF)
    constexpr uint64_t TURN_PLAYER_RADIO_ON               = 0x5F757FE3CEA9DC72ull; // b -> b
    constexpr uint64_t TURN_ENTITY_RADIO_ON               = 0x31B01D2DA84EFE7Bull; // h,b -> b
    constexpr uint64_t SET_ENTITY_RADIO_VOLUME            = 0x3ABE57D595F9AD3Full; // h,f32,b -> b

    // Object attach / detach / delete (verified GTA VI 1.0.2.1)
    constexpr uint64_t ATTACH_ENTITY_TO_ENTITY            = 0x54F86920946442C7ull; // h,h,i32,v3,v3,b,b,b,b,i32 -> void
    constexpr uint64_t DETACH_ENTITY                      = 0x4071352C9B321629ull; // h,b,b -> void
    constexpr uint64_t SET_ENTITY_COLLISION               = 0xF6BAC47309907DF6ull; // h,b,b,b -> void
    constexpr uint64_t DELETE_OBJECT                      = 0x78DD3D9C6CE6EBD9ull; // buf* -> void

    // Law / Wanted (verified GTA VI 1.0.2.1)
    constexpr uint64_t SET_POLICE_IGNORE_PLAYER           = 0x3CDC5451252F7504ull; // ped(h),b -> void
    constexpr uint64_t SET_VEHICLE_IS_STOLEN                = 0x200DA36593CD037Eull; // h,b -> void
    constexpr uint64_t SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER = 0x12C6863A44A5C057ull; // h,b -> void
    constexpr uint64_t SET_VEHICLE_INFLUENCES_WANTED_LEVEL  = 0x02AFE25D3E7BD0BFull; // h,b -> void

    // Tasks
    constexpr uint64_t TASK_VEHICLE_DRIVE_STRAIGHT_TO_PT  = 0x69A0F5D6F7600D04ull; // h,h,v3,f32,f32,u32,b -> void
    constexpr uint64_t TASK_VEHICLE_DRIVE_WANDER          = 0x62CC82FFB7FEBD6Aull; // h,h,f32,u32,b -> void
    constexpr uint64_t TASK_VEHICLE_TEMP_ACTION           = 0x4CC61ED63BD62311ull; // h,h,i32,i32 -> void
}  // namespace natives

constexpr uint32_t kGameBuild1021 = 1794606036u;
constexpr uint32_t kImageSize1021 = 0x0B06D000u;

// Lowercase JOAAT-32 hash (matches GTA VI mod item & slot hashes)
inline uint32_t joaat(const char* s) {
    uint32_t h = 0;
    if (!s) return 0;
    for (; *s; ++s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + ('a' - 'A'));
        h += c;
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

// Lowercase MurmurHash3-x64-128 low 64 bits (seed=0) — matches GTA VI 1.0.2.1 fragment/model keys.
inline uint64_t mm3_64(const char* s) {
    if (!s) return 0;
    auto rotl64 = [](uint64_t x, int r) -> uint64_t {
        return (x << r) | (x >> (64 - r));
    };
    auto fmix64 = [](uint64_t k) -> uint64_t {
        k ^= k >> 33;
        k *= 0xff51afd7ed558ccdull;
        k ^= k >> 33;
        k *= 0xc4ceb9fe1a85ec53ull;
        k ^= k >> 33;
        return k;
    };

    const size_t n = std::strlen(s);
    const size_t nblocks = n / 16;
    uint64_t h1 = 0, h2 = 0;
    constexpr uint64_t c1 = 0x87c37b91114253d5ull;
    constexpr uint64_t c2 = 0x4cf5ad432745937full;

    auto lowerByte = [&](size_t i) -> uint8_t {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + ('a' - 'A'));
        return static_cast<uint8_t>(c);
    };

    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1 = 0, k2 = 0;
        for (int b = 0; b < 8; ++b) {
            k1 |= static_cast<uint64_t>(lowerByte(i * 16 + b)) << (b * 8);
            k2 |= static_cast<uint64_t>(lowerByte(i * 16 + 8 + b)) << (b * 8);
        }
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729ull;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5ull;
    }

    uint64_t k1 = 0, k2 = 0;
    const size_t tail = nblocks * 16;
    for (size_t i = n - tail; i-- > 0; ) {
        if (i >= 8) k2 = (k2 << 8) | lowerByte(tail + i);
        else        k1 = (k1 << 8) | lowerByte(tail + i);
    }
    if ((n - tail) > 8) { k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; }
    if ((n - tail) > 0) { k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; }

    h1 ^= static_cast<uint64_t>(n);
    h2 ^= static_cast<uint64_t>(n);
    h1 += h2; h2 += h1;
    h1 = fmix64(h1); h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

}  // namespace sm
