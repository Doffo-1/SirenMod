// SirenMod.asi - Roof Customisation Sirens & Integrated SirenYield for GTA VI 1.0.2.1 (VODKA / ViceHook / VISE)
// Features:
//   - Mod Shop Roof Customisation menu (F8, or controller RB + D-pad Down), auto-prompts at Vice City/Leonida auto shops.
//   - Installs the 4 verified native GTA VI siren mod-item parts onto ANY vehicle or motorbike (real horn-toggled siren).
//   - Discovers and installs physical roof lightbar/beacon mod items from g_ModItemCatalog when present.
//   - Real 3D dynamic roof strobe lights (DRAW_LIGHT_WITH_RANGE positioned via GET_MODEL_DIMENSIONS) + wig-wag headlights/indicators.
//   - Optional WinMM synthesized siren audio fallback (ONLY plays when native siren audio is NOT active).
//   - Integrated SirenYield (Make Way v1.0) native C++20 engine with crash guards and Ctrl+J toggle.

#include "config.h"
#include "dualsense_hid.h"
#include "input_block.h"
#include "menu_window.h"
#include "siren_audio.h"
#include "siren_yield.h"
#include "vh_api.h"
#include "vmods.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace sm {

ViceHookApi g_vh{};

namespace {

HMODULE g_module = nullptr;
std::string g_iniPath;
Config g_cfg;

// Input flags set in keyboard handler, consumed on script thread.
std::atomic<bool> g_keyMenu{false};
std::atomic<bool> g_keyUp{false};
std::atomic<bool> g_keyDown{false};
std::atomic<bool> g_keyLeft{false};
std::atomic<bool> g_keyRight{false};
std::atomic<bool> g_keyEnter{false};
std::atomic<bool> g_keyBack{false};
std::atomic<bool> g_keyTabPrev{false};
std::atomic<bool> g_keyTabNext{false};
std::atomic<bool> g_keyYieldToggle{false};
std::atomic<bool> g_keyStrobeToggle{false};
std::atomic<bool> g_stopRequested{false};
std::atomic<int> g_rebindTarget{0};     // 0=none, 1=menu, 2=strobe (Shift+), 3=yield (Ctrl+)
std::atomic<int> g_rebindCapturedVk{0}; // >0 = captured VK, -1 = cancelled (Esc)

// Verified GTA VI Customs / Vehicle Mod Shops ONLY (Pay 'n' Spray, paint/vinyl, body/repair shops excluded).
struct ModShopLoc {
    const char* name;
    float x;
    float y;
};
constexpr ModShopLoc kModShops[] = {
    {"Lowballers Customs",         -2243.9f,   287.8f}, // Balsero, Vice City (Lowriders)
    {"Rideout Customs",             -870.0f,   972.5f}, // Crosstown, Vice City (Donks)
    {"Stockyard Speedshop",         -241.5f,  1953.8f}, // Stockyard, Vice City (Hot Rods)
    {"Euroform Automotive",        -1164.0f,  -119.0f}, // Little Cuba, Vice City (Luxury Cars)
    {"Capri Classic",              -6633.5f,  -136.5f}, // Capri (Muscle Cars)
    {"One-Eyed Willie's Customs",  -1842.7f,  5649.9f}, // North Leonard County (Off-Road)
    {"Two Wheel Fury Motorsports", -2064.1f, -2109.7f}, // Southside, Vice City (Sports Bikes)
};

// User-saved extra Customs shops (e.g. Vice Auto Customs, Coastal Auto Care, Wasteland Off-Road,
// Dirt Merchants, Ledford Motorcycle Workshop, Whisler Motorsport) persisted in [ExtraShops].
struct ExtraShopLoc {
    std::string name;
    float x = 0.0f;
    float y = 0.0f;
};
std::vector<ExtraShopLoc> g_extraShops;

void loadExtraShops() {
    g_extraShops.clear();
    const int count = ini_detail::readInt(g_iniPath.c_str(), "ExtraShops", "Count", 0);
    for (int i = 0; i < count && i < 32; ++i) {
        char kName[32], kX[32], kY[32];
        std::snprintf(kName, sizeof(kName), "Shop%d_Name", i);
        std::snprintf(kX, sizeof(kX), "Shop%d_X", i);
        std::snprintf(kY, sizeof(kY), "Shop%d_Y", i);
        std::string name = ini_detail::readString(g_iniPath.c_str(), "ExtraShops", kName, "");
        if (name.empty()) continue;
        float x = ini_detail::readFloat(g_iniPath.c_str(), "ExtraShops", kX, 0.0f);
        float y = ini_detail::readFloat(g_iniPath.c_str(), "ExtraShops", kY, 0.0f);
        g_extraShops.push_back({name, x, y});
    }
    if (!g_extraShops.empty()) {
        logf("[SirenMod] loaded %d extra Customs shop(s) from INI", static_cast<int>(g_extraShops.size()));
    }
}

void addCurrentSpotAsExtraShop(const Vehicle& veh) {
    if (!veh.valid() || !g_vh.nativeExists(natives::GET_ENTITY_COORDS)) return;
    if (g_extraShops.size() >= 32) return;
    const Vector3 pos = invoke<Vector3>(natives::GET_ENTITY_COORDS, veh, true);
    const int idx = static_cast<int>(g_extraShops.size());
    char nameBuf[64], kName[32], kX[32], kY[32];
    std::snprintf(nameBuf, sizeof(nameBuf), "Custom Shop #%d", idx + 1);
    std::snprintf(kName, sizeof(kName), "Shop%d_Name", idx);
    std::snprintf(kX, sizeof(kX), "Shop%d_X", idx);
    std::snprintf(kY, sizeof(kY), "Shop%d_Y", idx);
    g_extraShops.push_back({nameBuf, pos.x, pos.y});
    ini_detail::writeInt(g_iniPath.c_str(), "ExtraShops", "Count", static_cast<int>(g_extraShops.size()));
    ini_detail::writeString(g_iniPath.c_str(), "ExtraShops", kName, nameBuf);
    ini_detail::writeFloat(g_iniPath.c_str(), "ExtraShops", kX, pos.x);
    ini_detail::writeFloat(g_iniPath.c_str(), "ExtraShops", kY, pos.y);
    logf("[SirenMod] saved extra Customs shop '%s' at (%.1f, %.1f)", nameBuf, pos.x, pos.y);
}

struct EntityKey {
    uint64_t a = 0, b = 0;
    bool operator==(const EntityKey& o) const { return a == o.a && b == o.b; }
};
struct EntityKeyHash {
    size_t operator()(const EntityKey& k) const noexcept {
        uint64_t x = k.a ^ (k.b * 0x9E3779B97F4A7C15ull);
        x ^= x >> 31;
        return static_cast<size_t>(x);
    }
};

// Verified standalone lightbar fragment models from GTA VI 1.0.2.1 FragmentList.ini
struct RoofBarModel {
    const char* label;
    const char* modelName;
    bool isAmber;
};
constexpr RoofBarModel kRoofBarModels[] = {
    {"Lightbar 1A",          "cmn_siren_roofbar1_01",          false},
    {"Lightbar 1B",          "cmn_siren_roofbar1_02",          false},
    {"Lightbar 1B (Tinted)", "cmn_siren_roofbar1_02_tinted_rb",false},
    {"Lightbar 1C",          "cmn_siren_roofbar1_03",          false},
    {"Lightbar 1D",          "cmn_siren_roofbar1_04",          false},
    {"Lightbar 1E",          "cmn_siren_roofbar1_05",          false},
    {"Round Beacon (Small)", "cmn_siren_roof_round_01_sml_x1", false},
    {"Round Beacon (Med)",   "cmn_siren_roof_round_01_med_x1", false},
    {"Amber Beacon",         "cmn_siren_roof_round_02a_am_x1", true},
};

struct VehicleSirenState {
    bool strobeArmed = false;      // roof 3D lights follow siren (or forced on)
    bool strobeForceOn = false;    // manual strobe-only mode (for cars without native siren)
    double previewUntil = 0.0;     // brief visual flash preview after installing in Customs shop
    bool nativeMutedForMusic = false;
    bool stealthApplied = false;   // vehicle marked owned/not-stolen/no-wanted-influence
    Object attachedBarObj{};       // roof-mounted lightbar prop spawned via ViceHook spawnObject
    int attachedBarIdx = -1;
    std::vector<vmods::Part> originalParts; // snapshot before install so hood/body panels can always be restored
    std::vector<uint32_t> fittedRoofHashes;
    bool lightsCurrentlyOverridden = false;
};

std::unordered_map<EntityKey, VehicleSirenState, EntityKeyHash> g_vehStates;

// Persistent crash-guard slots for optional light/audio/attach/stealth natives (saved under [Guard] in SirenMod.ini)
enum class OptGuard : int {
    OffsetWorld = 0,
    DrawLight = 1,
    Fullbeam = 2,
    Indicator = 3,
    RadioIsOn = 4,
    RadioStationIdx = 5,
    RadioTurnPlayerOn = 6,
    RadioTurnEntityOn = 7,
    RadioSetVolume = 8,
    MuteSirens = 9,
    AttachEntity = 10,
    DetachEntity = 11,
    SetCollision = 12,
    DeleteObject = 13,
    PoliceIgnore = 14,
    VehStolen = 15,
    VehOwned = 16,
    VehInfluenceWanted = 17,
    Count = 18
};
enum class GuardState : int { Untested = 0, Ok = 1, Broken = 2 };
GuardState g_optGuards[static_cast<int>(OptGuard::Count)] = {};

const char* optGuardName(OptGuard id) {
    switch (id) {
        case OptGuard::OffsetWorld:        return "GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS";
        case OptGuard::DrawLight:          return "DRAW_LIGHT_WITH_RANGE";
        case OptGuard::Fullbeam:           return "SET_VEHICLE_FULLBEAM";
        case OptGuard::Indicator:          return "SET_VEHICLE_INDICATOR_LIGHTS";
        case OptGuard::RadioIsOn:          return "GET_LOCAL_PLAYER_RADIO_IS_ON";
        case OptGuard::RadioStationIdx:    return "GET_PLAYER_RADIO_STATION_INDEX";
        case OptGuard::RadioTurnPlayerOn:  return "TURN_PLAYER_RADIO_ON";
        case OptGuard::RadioTurnEntityOn:  return "TURN_ENTITY_RADIO_ON";
        case OptGuard::RadioSetVolume:     return "SET_ENTITY_RADIO_VOLUME";
        case OptGuard::MuteSirens:         return "SET_VEHICLE_HAS_MUTED_SIRENS";
        case OptGuard::AttachEntity:       return "ATTACH_ENTITY_TO_ENTITY";
        case OptGuard::DetachEntity:       return "DETACH_ENTITY";
        case OptGuard::SetCollision:       return "SET_ENTITY_COLLISION";
        case OptGuard::DeleteObject:       return "DELETE_OBJECT";
        case OptGuard::PoliceIgnore:       return "SET_POLICE_IGNORE_PLAYER";
        case OptGuard::VehStolen:          return "SET_VEHICLE_IS_STOLEN";
        case OptGuard::VehOwned:           return "SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER";
        case OptGuard::VehInfluenceWanted: return "SET_VEHICLE_INFLUENCES_WANTED_LEVEL";
        default:                           return "UNKNOWN";
    }
}

void initOptGuards() {
    for (int i = 0; i < static_cast<int>(OptGuard::Count); ++i) {
        const auto id = static_cast<OptGuard>(i);
        std::string s = ini_detail::readString(g_iniPath.c_str(), "Guard", optGuardName(id), "untested");
        if (s == "pending") {
            s = "broken";
            ini_detail::writeString(g_iniPath.c_str(), "Guard", optGuardName(id), "broken");
            logf("[SirenMod] guard: %s faulted last time; keeping disabled", optGuardName(id));
        }
        if (s == "ok") g_optGuards[i] = GuardState::Ok;
        else if (s == "broken") g_optGuards[i] = GuardState::Broken;
        else g_optGuards[i] = GuardState::Untested;
    }
}

bool optGuardBegin(OptGuard id, uint64_t hash) {
    auto& st = g_optGuards[static_cast<int>(id)];
    if (st == GuardState::Broken) return false;
    if (!g_vh.nativeExists(hash)) {
        st = GuardState::Broken;
        ini_detail::writeString(g_iniPath.c_str(), "Guard", optGuardName(id), "broken");
        return false;
    }
    if (st == GuardState::Untested) {
        ini_detail::writeString(g_iniPath.c_str(), "Guard", optGuardName(id), "pending");
        logf("[SirenMod] guard: first call of %s", optGuardName(id));
    }
    return true;
}

void optGuardOk(OptGuard id) {
    auto& st = g_optGuards[static_cast<int>(id)];
    if (st != GuardState::Ok) {
        st = GuardState::Ok;
        ini_detail::writeString(g_iniPath.c_str(), "Guard", optGuardName(id), "ok");
        logf("[SirenMod] guard: %s -> ok", optGuardName(id));
    }
}

// UI state
bool g_menuOpen = false;
int g_menuTab = 0; // 0 = Roof Sirens, 1 = SirenYield
int g_menuSel = 0;
double g_clock = 0.0;
double g_lastTickMs = 0.0;
double g_bannerUntil = 0.0;
std::string g_bannerText;
WORD g_prevPadButtons = 0;
int g_padRepeatDir = 0; // 1=up, 2=down, 3=left, 4=right
double g_padNextRepeatAt = 0.0;
bool g_prevFullbeamPhase = false;
bool g_hasCachedSirenCheck = false;
Vehicle g_cachedCheckVeh{};
bool g_cachedHasNativeSiren = false;
int g_cachedNativeSirenCount = 0;
double g_nextSirenCheckAt = 0.0;
bool g_cachedHasRoof = false;
const char* g_nearbyShop = nullptr;
double g_nextShopCheckAt = 0.0;
double g_strobeTimer = 0.0;
int g_strobeStep = 0;
Vehicle g_lastOverrideVeh{};
Vehicle g_lastMutedVeh{};
bool g_musicPlaying = false;
bool g_wasMusicOnBeforeSiren = false;
bool g_prevAnySirenOn = false;
double g_nextRadioCheckAt = 0.0;
bool g_lastRadioDuckApplied = false;
bool g_policeIgnoreApplied = false;
Ped g_lastIgnoredPed{};
Vehicle g_verifyRemoveVeh{};
double g_verifyRemoveAt = 0.0;
Vehicle g_radioRetryVeh{};
double g_radioRetryAt = 0.0;

void showBanner(const std::string& text, double seconds = 2.4) {
    g_bannerText = text;
    g_bannerUntil = g_clock + seconds;
    // Avoid triggering ViceHook's fullscreen layered overlay when native popup mode is on.
    if (!g_cfg.use_native_popup && !g_menuOpen && g_vh.showNotification) {
        g_vh.showNotification(text.c_str());
    }
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (isUpNow || wasDownBefore) return;
    const int rebind = g_rebindTarget.load(std::memory_order_acquire);
    if (rebind != 0) {
        if (key == VK_ESCAPE) {
            g_rebindCapturedVk.store(-1, std::memory_order_release);
            return;
        }
        // Ignore bare modifier keys and reserved ViceHook keys (Insert reload, ` console).
        switch (key) {
            case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
            case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
            case VK_MENU: case VK_LMENU: case VK_RMENU:
            case VK_INSERT: case VK_OEM_3:
                return;
            default:
                break;
        }
        if (key >= 0x08 && key <= 0xFE) {
            g_rebindCapturedVk.store(static_cast<int>(key), std::memory_order_release);
        }
        return;
    }

    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    if (key == static_cast<DWORD>(g_cfg.menu_key)) {
        g_keyMenu.store(true, std::memory_order_relaxed);
        return;
    }
    if (ctrl && key == static_cast<DWORD>(g_cfg.yield_toggle_key)) {
        g_keyYieldToggle.store(true, std::memory_order_relaxed);
        return;
    }
    if (shift && key == static_cast<DWORD>(g_cfg.strobe_key)) {
        g_keyStrobeToggle.store(true, std::memory_order_relaxed);
        return;
    }
    if (!g_menuOpen) {
        // Also allow VK_GAMEPAD_* combo fallback if sent via keyboard handler
        return;
    }

    switch (key) {
        case VK_UP:
#ifdef VK_GAMEPAD_DPAD_UP
        case VK_GAMEPAD_DPAD_UP:
#endif
            g_keyUp.store(true, std::memory_order_relaxed); break;
        case VK_DOWN:
#ifdef VK_GAMEPAD_DPAD_DOWN
        case VK_GAMEPAD_DPAD_DOWN:
#endif
            g_keyDown.store(true, std::memory_order_relaxed); break;
        case VK_LEFT:
#ifdef VK_GAMEPAD_DPAD_LEFT
        case VK_GAMEPAD_DPAD_LEFT:
#endif
            g_keyLeft.store(true, std::memory_order_relaxed); break;
        case VK_RIGHT:
#ifdef VK_GAMEPAD_DPAD_RIGHT
        case VK_GAMEPAD_DPAD_RIGHT:
#endif
            g_keyRight.store(true, std::memory_order_relaxed); break;
        case VK_RETURN:
#ifdef VK_GAMEPAD_A
        case VK_GAMEPAD_A:
#endif
            g_keyEnter.store(true, std::memory_order_relaxed); break;
        case VK_BACK:
        case VK_ESCAPE:
#ifdef VK_GAMEPAD_B
        case VK_GAMEPAD_B:
#endif
            g_keyBack.store(true, std::memory_order_relaxed); break;
        case 'Q':
        case VK_PRIOR:
#ifdef VK_GAMEPAD_LEFT_SHOULDER
        case VK_GAMEPAD_LEFT_SHOULDER:
#endif
            g_keyTabPrev.store(true, std::memory_order_relaxed); break;
        case VK_TAB:
        case VK_NEXT:
#ifdef VK_GAMEPAD_RIGHT_SHOULDER
        case VK_GAMEPAD_RIGHT_SHOULDER:
#endif
            g_keyTabNext.store(true, std::memory_order_relaxed); break;
        default: break;
    }
}

void getStrobeRGB(int colorIdx, int* r1, int* g1, int* b1, int* r2, int* g2, int* b2) {
    switch (static_cast<StrobeColor>(colorIdx)) {
        case StrobeColor::BlueBlue:
            *r1 = 25; *g1 = 90;  *b1 = 255;
            *r2 = 25; *g2 = 130; *b2 = 255;
            break;
        case StrobeColor::RedWhite:
            *r1 = 255; *g1 = 25;  *b1 = 25;
            *r2 = 255; *g2 = 245; *b2 = 225;
            break;
        case StrobeColor::Amber:
            *r1 = 255; *g1 = 155; *b1 = 10;
            *r2 = 255; *g2 = 195; *b2 = 35;
            break;
        case StrobeColor::RedBlue:
        default:
            *r1 = 255; *g1 = 20;  *b1 = 25;
            *r2 = 20;  *g2 = 95;  *b2 = 255;
            break;
    }
}

void clearVehicleLightOverrides(const Vehicle& veh) {
    if (!veh.valid()) return;
    if (g_vh.nativeExists(natives::DOES_ENTITY_EXIST) && !invoke<bool>(natives::DOES_ENTITY_EXIST, veh)) return;
    if (g_optGuards[static_cast<int>(OptGuard::Fullbeam)] == GuardState::Ok &&
        g_vh.nativeExists(natives::SET_VEHICLE_FULLBEAM)) {
        invoke<void>(natives::SET_VEHICLE_FULLBEAM, veh, false);
    }
    if (g_optGuards[static_cast<int>(OptGuard::Indicator)] == GuardState::Ok &&
        g_vh.nativeExists(natives::SET_VEHICLE_INDICATOR_LIGHTS)) {
        invoke<void>(natives::SET_VEHICLE_INDICATOR_LIGHTS, veh, 0, false);
        invoke<void>(natives::SET_VEHICLE_INDICATOR_LIGHTS, veh, 1, false);
    }
}

void setNativeSirenMuted(const Vehicle& veh, bool muted) {
    if (!veh.valid()) return;
    if (g_vh.nativeExists(natives::DOES_ENTITY_EXIST) && !invoke<bool>(natives::DOES_ENTITY_EXIST, veh)) return;
    if (optGuardBegin(OptGuard::MuteSirens, natives::SET_VEHICLE_HAS_MUTED_SIRENS)) {
        invoke<void>(natives::SET_VEHICLE_HAS_MUTED_SIRENS, veh, muted);
        optGuardOk(OptGuard::MuteSirens);
    }
}

int queryRadioStationIndex() {
    if (optGuardBegin(OptGuard::RadioStationIdx, natives::GET_PLAYER_RADIO_STATION_INDEX)) {
        const int idx = invoke<int>(natives::GET_PLAYER_RADIO_STATION_INDEX);
        optGuardOk(OptGuard::RadioStationIdx);
        return idx;
    }
    return -1;
}

bool queryIsRadioMusicPlaying() {
    bool on = false;
    if (optGuardBegin(OptGuard::RadioIsOn, natives::GET_LOCAL_PLAYER_RADIO_IS_ON)) {
        on = invoke<bool>(natives::GET_LOCAL_PLAYER_RADIO_IS_ON);
        optGuardOk(OptGuard::RadioIsOn);
    }
    if (!on) {
        const int idx = queryRadioStationIndex();
        if (idx >= 0 && idx < 255) on = true;
    }
    return on;
}

void enableVehicleRadio(const Vehicle& veh, const char* reason = "auto") {
    const bool beforeOn = queryIsRadioMusicPlaying();
    const int beforeSt = queryRadioStationIndex();
    bool retP = false, retE = false, retV = false;
    if (optGuardBegin(OptGuard::RadioTurnPlayerOn, natives::TURN_PLAYER_RADIO_ON)) {
        retP = invoke<bool>(natives::TURN_PLAYER_RADIO_ON, true);
        optGuardOk(OptGuard::RadioTurnPlayerOn);
    }
    if (veh.valid() && optGuardBegin(OptGuard::RadioTurnEntityOn, natives::TURN_ENTITY_RADIO_ON)) {
        retE = invoke<bool>(natives::TURN_ENTITY_RADIO_ON, veh, true);
        optGuardOk(OptGuard::RadioTurnEntityOn);
    }
    if (veh.valid() && optGuardBegin(OptGuard::RadioSetVolume, natives::SET_ENTITY_RADIO_VOLUME)) {
        retV = invoke<bool>(natives::SET_ENTITY_RADIO_VOLUME, veh, 1.0f, true);
        optGuardOk(OptGuard::RadioSetVolume);
    }
    const bool afterOn = queryIsRadioMusicPlaying();
    const int afterSt = queryRadioStationIndex();
    logf("[SirenMod] radio(%s): before(on=%d,st=%d) ret(p=%d,e=%d,v=%d) -> after(on=%d,st=%d)",
         reason ? reason : "auto", beforeOn ? 1 : 0, beforeSt,
         retP ? 1 : 0, retE ? 1 : 0, retV ? 1 : 0,
         afterOn ? 1 : 0, afterSt);
}

void getSafeRoofOffset(float* outRoofZ, float* outHalfWidth) {
    // Follows the user's configured Roof Lightbar mount height so the 3D flashing
    // glow stays locked onto the top of the physical lightbar / roof.
    *outRoofZ = g_cfg.bar_offset_z + g_cfg.strobe_height_offset;
    *outHalfWidth = 0.45f;
}

void removeLegacyModSlotRoofBars(const Vehicle& veh, VehicleSirenState& st) {
    // Only remove cmn_siren_* lightbars that are ACTUALLY currently installed on this vehicle.
    // Blindly calling removeModItemAndSlot on uninstalled cmn_siren_roofbar* items resolves
    // shared slot 0x3B15E7E2, which rips off the car's own hood/body part (0x17BE2B92) and
    // can knock out one of the 4 native siren parts!
    vmods::Info info{};
    std::vector<vmods::Part> now;
    if (vmods::inspect(veh, &info) && info.compC1E && vmods::readParts(info, &now)) {
        for (const auto& p : now) {
            bool isCoreSiren = false;
            for (uint32_t sh : vmods::kSirenParts) {
                if (p.hash == sh) { isCoreSiren = true; break; }
            }
            if (!isCoreSiren && vmods::isSirenOrLightbarHash(p.hash)) {
                logf("[SirenMod] vmods: removing installed legacy lightbar 0x%08X", p.hash);
                vmods::removeModItemAndSlot(veh, p.hash);
            }
        }
    }
    for (uint32_t h : st.fittedRoofHashes) {
        vmods::removeModItem(veh, h);
    }
    st.fittedRoofHashes.clear();
}

void detachAndDeleteBar(VehicleSirenState& st) {
    if (!st.attachedBarObj.valid()) {
        st.attachedBarIdx = -1;
        return;
    }
    Object obj = st.attachedBarObj;
    if (g_vh.nativeExists(natives::DOES_ENTITY_EXIST) && invoke<bool>(natives::DOES_ENTITY_EXIST, obj)) {
        if (optGuardBegin(OptGuard::DetachEntity, natives::DETACH_ENTITY)) {
            invoke<void>(natives::DETACH_ENTITY, obj, false, false);
            optGuardOk(OptGuard::DetachEntity);
        }
        if (optGuardBegin(OptGuard::DeleteObject, natives::DELETE_OBJECT)) {
            invoke<void>(natives::DELETE_OBJECT, reinterpret_cast<uint64_t>(&obj));
            optGuardOk(OptGuard::DeleteObject);
        }
    }
    st.attachedBarObj = Object{};
    st.attachedBarIdx = -1;
}

void reattachRoofBar(const Vehicle& veh, VehicleSirenState& st) {
    if (!veh.valid() || !st.attachedBarObj.valid()) return;
    if (g_vh.nativeExists(natives::DOES_ENTITY_EXIST) &&
        (!invoke<bool>(natives::DOES_ENTITY_EXIST, st.attachedBarObj) ||
         !invoke<bool>(natives::DOES_ENTITY_EXIST, veh))) {
        st.attachedBarObj = Object{};
        st.attachedBarIdx = -1;
        return;
    }
    if (optGuardBegin(OptGuard::SetCollision, natives::SET_ENTITY_COLLISION)) {
        invoke<void>(natives::SET_ENTITY_COLLISION, st.attachedBarObj, false, false, false);
        optGuardOk(OptGuard::SetCollision);
    }
    if (optGuardBegin(OptGuard::AttachEntity, natives::ATTACH_ENTITY_TO_ENTITY)) {
        constexpr float kDegToRad = 3.14159265f / 180.0f;
        const Vector3 pos{g_cfg.bar_offset_x, g_cfg.bar_offset_y, g_cfg.bar_offset_z, 0.0f};
        const Vector3 rot{0.0f, 0.0f, static_cast<float>(g_cfg.bar_yaw_deg) * kDegToRad, 0.0f};
        invoke<void>(natives::ATTACH_ENTITY_TO_ENTITY,
                     st.attachedBarObj, veh, -1, pos, rot,
                     false, false, false, false, 2);
        optGuardOk(OptGuard::AttachEntity);
    }
}

bool spawnAndAttachRoofBar(const Vehicle& veh, VehicleSirenState& st, int barIdx, const char** errOut) {
    if (errOut) *errOut = nullptr;
    constexpr int kCount = static_cast<int>(sizeof(kRoofBarModels) / sizeof(kRoofBarModels[0]));
    if (!veh.valid() || barIdx < 0 || barIdx >= kCount) {
        if (errOut) *errOut = "Invalid vehicle or lightbar index";
        return false;
    }
    if (!g_vh.spawnObject) {
        if (errOut) *errOut = "ViceHook spawnObject unavailable";
        return false;
    }
    detachAndDeleteBar(st);
    removeLegacyModSlotRoofBars(veh, st);

    const auto& bar = kRoofBarModels[barIdx];
    const uint64_t key = mm3_64(bar.modelName);
    Vector3 spawnPos{};
    if (g_vh.nativeExists(natives::GET_ENTITY_COORDS)) {
        spawnPos = invoke<Vector3>(natives::GET_ENTITY_COORDS, veh, true);
    }
    spawnPos.z += g_cfg.bar_offset_z + 0.5f;

    Object obj{};
    if (!g_vh.spawnObject(key, spawnPos, &obj) || !obj.valid()) {
        logf("[SirenMod] roofbar: spawnObject failed for %s (0x%016llX)",
             bar.modelName, static_cast<unsigned long long>(key));
        if (errOut) *errOut = "Could not spawn lightbar object";
        return false;
    }
    st.attachedBarObj = obj;
    st.attachedBarIdx = barIdx;
    reattachRoofBar(veh, st);
    logf("[SirenMod] roofbar: mounted %s (0x%016llX) at (%.2f, %.2f, %.2f) yaw=%d",
         bar.modelName, static_cast<unsigned long long>(key),
         g_cfg.bar_offset_x, g_cfg.bar_offset_y, g_cfg.bar_offset_z, g_cfg.bar_yaw_deg);
    return true;
}

void setPoliceStealth(const Ped& ped, const Vehicle& veh, bool active) {
    if (active && veh.valid() && ped.valid()) {
        auto it = g_vehStates.find({veh.a, veh.b});
        if (it != g_vehStates.end() && !it->second.stealthApplied) {
            if (optGuardBegin(OptGuard::VehStolen, natives::SET_VEHICLE_IS_STOLEN)) {
                invoke<void>(natives::SET_VEHICLE_IS_STOLEN, veh, false);
                optGuardOk(OptGuard::VehStolen);
            }
            if (optGuardBegin(OptGuard::VehOwned, natives::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER)) {
                invoke<void>(natives::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER, veh, true);
                optGuardOk(OptGuard::VehOwned);
            }
            if (optGuardBegin(OptGuard::VehInfluenceWanted, natives::SET_VEHICLE_INFLUENCES_WANTED_LEVEL)) {
                invoke<void>(natives::SET_VEHICLE_INFLUENCES_WANTED_LEVEL, veh, false);
                optGuardOk(OptGuard::VehInfluenceWanted);
            }
            it->second.stealthApplied = true;
        }
        if (!g_policeIgnoreApplied || g_lastIgnoredPed != ped) {
            if (optGuardBegin(OptGuard::PoliceIgnore, natives::SET_POLICE_IGNORE_PLAYER)) {
                invoke<void>(natives::SET_POLICE_IGNORE_PLAYER, ped, true);
                optGuardOk(OptGuard::PoliceIgnore);
                g_policeIgnoreApplied = true;
                g_lastIgnoredPed = ped;
            }
        }
    } else if (g_policeIgnoreApplied) {
        const Ped target = g_lastIgnoredPed.valid() ? g_lastIgnoredPed : ped;
        if (target.valid() && g_vh.nativeExists(natives::DOES_ENTITY_EXIST) &&
            invoke<bool>(natives::DOES_ENTITY_EXIST, target) &&
            g_optGuards[static_cast<int>(OptGuard::PoliceIgnore)] == GuardState::Ok) {
            invoke<void>(natives::SET_POLICE_IGNORE_PLAYER, target, false);
        }
        g_policeIgnoreApplied = false;
        g_lastIgnoredPed = Ped{};
    }
}

const char* findNearbyModShop(const Vehicle& veh) {
    if (!veh.valid() || !g_vh.nativeExists(natives::GET_ENTITY_COORDS)) return nullptr;
    const Vector3 pos = invoke<Vector3>(natives::GET_ENTITY_COORDS, veh, true);
    const float r2 = g_cfg.modshop_radius_m * g_cfg.modshop_radius_m;
    for (const auto& s : kModShops) {
        const float dx = pos.x - s.x;
        const float dy = pos.y - s.y;
        if ((dx * dx + dy * dy) <= r2) {
            return s.name;
        }
    }
    for (const auto& s : g_extraShops) {
        const float dx = pos.x - s.x;
        const float dy = pos.y - s.y;
        if ((dx * dx + dy * dy) <= r2) {
            return s.name.c_str();
        }
    }
    return nullptr;
}

void updateVehicleRoofStatus(const Vehicle& veh, bool force = false) {
    if (!veh.valid()) {
        g_hasCachedSirenCheck = false;
        g_cachedHasNativeSiren = false;
        g_cachedNativeSirenCount = 0;
        g_cachedHasRoof = false;
        return;
    }
    if (!force && g_hasCachedSirenCheck && veh == g_cachedCheckVeh && g_clock < g_nextSirenCheckAt) {
        return;
    }
    g_cachedCheckVeh = veh;
    g_hasCachedSirenCheck = true;
    g_nextSirenCheckAt = g_clock + 1.0;
    g_cachedHasNativeSiren = vmods::hasNativeSiren(veh, &g_cachedNativeSirenCount);
    g_cachedHasRoof = g_vh.nativeExists(natives::DOES_VEHICLE_HAVE_ROOF)
                          ? invoke<bool>(natives::DOES_VEHICLE_HAVE_ROOF, veh)
                          : true;
}

VehicleSirenState& getVehState(const Vehicle& veh) {
    if (g_vehStates.size() > 64) {
        for (auto it = g_vehStates.begin(); it != g_vehStates.end(); ) {
            const Vehicle v{it->first.a, it->first.b};
            if (g_vh.nativeExists(natives::DOES_ENTITY_EXIST) && !invoke<bool>(natives::DOES_ENTITY_EXIST, v)) {
                it = g_vehStates.erase(it);
            } else {
                ++it;
            }
        }
    }
    return g_vehStates[{veh.a, veh.b}];
}

void applyStrobeFrame(const Vehicle& veh, float dt, bool active) {
    if (!active || !veh.valid()) {
        if (g_lastOverrideVeh.valid()) {
            clearVehicleLightOverrides(g_lastOverrideVeh);
            auto it = g_vehStates.find({g_lastOverrideVeh.a, g_lastOverrideVeh.b});
            if (it != g_vehStates.end()) it->second.lightsCurrentlyOverridden = false;
            g_lastOverrideVeh = Vehicle{};
        }
        return;
    }

    if (g_lastOverrideVeh.valid() && g_lastOverrideVeh != veh) {
        clearVehicleLightOverrides(g_lastOverrideVeh);
    }
    g_lastOverrideVeh = veh;
    VehicleSirenState& st = getVehState(veh);

    // Advance strobe pattern step
    double stepPeriod = 0.14;
    if (g_cfg.strobe_pattern == static_cast<int>(StrobePattern::DoubleFlash)) stepPeriod = 0.085;
    else if (g_cfg.strobe_pattern == static_cast<int>(StrobePattern::WigWag)) stepPeriod = 0.18;
    else if (g_cfg.strobe_pattern == static_cast<int>(StrobePattern::Sweep)) stepPeriod = 0.065;

    g_strobeTimer += dt;
    bool stepChanged = false;
    if (g_strobeTimer >= stepPeriod) {
        g_strobeTimer = 0.0;
        g_strobeStep = (g_strobeStep + 1) % 8;
        stepChanged = true;
    }

    bool leftOn = false, rightOn = false;
    switch (static_cast<StrobePattern>(g_cfg.strobe_pattern)) {
        case StrobePattern::DoubleFlash:
            // L, off, L, off, R, off, R, off
            leftOn  = (g_strobeStep == 0 || g_strobeStep == 2);
            rightOn = (g_strobeStep == 4 || g_strobeStep == 6);
            break;
        case StrobePattern::WigWag:
            leftOn  = (g_strobeStep % 2 == 0);
            rightOn = (g_strobeStep % 2 == 1);
            break;
        case StrobePattern::Sweep:
            // sweeping intensity across roof
            leftOn  = (g_strobeStep >= 0 && g_strobeStep <= 3);
            rightOn = (g_strobeStep >= 3 && g_strobeStep <= 6);
            break;
        case StrobePattern::Alternating:
        default:
            leftOn  = (g_strobeStep < 4);
            rightOn = (g_strobeStep >= 4);
            break;
    }

    if (g_cfg.strobe_dynamic_lights &&
        optGuardBegin(OptGuard::OffsetWorld, natives::GET_OFFSET_FROM_ENTITY_IN_WORLD) &&
        optGuardBegin(OptGuard::DrawLight, natives::DRAW_LIGHT_WITH_RANGE)) {
        float roofZ = 0.88f, halfW = 0.45f;
        getSafeRoofOffset(&roofZ, &halfW);
        const float z = roofZ;
        const float yOff = g_cfg.bar_offset_y;

        int r1, g1, b1, r2, g2, b2;
        getStrobeRGB(g_cfg.strobe_color, &r1, &g1, &b1, &r2, &g2, &b2);

        if (leftOn) {
            float xOff = g_cfg.bar_offset_x - halfW;
            if (g_cfg.strobe_pattern == static_cast<int>(StrobePattern::Sweep)) {
                xOff = g_cfg.bar_offset_x - halfW + (static_cast<float>(g_strobeStep) / 3.0f) * halfW;
            }
            const Vector3 lpos = invoke<Vector3>(natives::GET_OFFSET_FROM_ENTITY_IN_WORLD, veh,
                                                 Vector3{xOff, yOff, z, 0.0f});
            optGuardOk(OptGuard::OffsetWorld);
            invoke<void>(natives::DRAW_LIGHT_WITH_RANGE, lpos, r1, g1, b1,
                         g_cfg.strobe_range, g_cfg.strobe_intensity);
            optGuardOk(OptGuard::DrawLight);
        }
        if (rightOn) {
            float xOff = g_cfg.bar_offset_x + halfW;
            if (g_cfg.strobe_pattern == static_cast<int>(StrobePattern::Sweep)) {
                xOff = g_cfg.bar_offset_x + static_cast<float>(g_strobeStep - 3) / 3.0f * halfW;
            }
            const Vector3 rpos = invoke<Vector3>(natives::GET_OFFSET_FROM_ENTITY_IN_WORLD, veh,
                                                 Vector3{xOff, yOff, z, 0.0f});
            optGuardOk(OptGuard::OffsetWorld);
            invoke<void>(natives::DRAW_LIGHT_WITH_RANGE, rpos, r2, g2, b2,
                         g_cfg.strobe_range, g_cfg.strobe_intensity);
            optGuardOk(OptGuard::DrawLight);
        }
    }

    if (g_cfg.strobe_headlights && stepChanged) {
        const bool fb = (leftOn && !rightOn);
        if (fb != g_prevFullbeamPhase) {
            g_prevFullbeamPhase = fb;
            if (optGuardBegin(OptGuard::Fullbeam, natives::SET_VEHICLE_FULLBEAM)) {
                invoke<void>(natives::SET_VEHICLE_FULLBEAM, veh, fb);
                optGuardOk(OptGuard::Fullbeam);
            }
            if (optGuardBegin(OptGuard::Indicator, natives::SET_VEHICLE_INDICATOR_LIGHTS)) {
                // In GTA VI 1.0.2.1: turnSignal 0 = right, !=0 = left
                invoke<void>(natives::SET_VEHICLE_INDICATOR_LIGHTS, veh, 1, leftOn);
                invoke<void>(natives::SET_VEHICLE_INDICATOR_LIGHTS, veh, 0, rightOn);
                optGuardOk(OptGuard::Indicator);
            }
            st.lightsCurrentlyOverridden = true;
        }
    } else if (!g_cfg.strobe_headlights && st.lightsCurrentlyOverridden) {
        clearVehicleLightOverrides(veh);
        st.lightsCurrentlyOverridden = false;
    }
}

struct MenuRow {
    std::string label;
    std::string value;
    int actionId = 0;
    int barIdx = -1;
};

std::vector<MenuRow> buildMenuRows(const Vehicle& veh) {
    std::vector<MenuRow> rows;
    const VehicleSirenState* st = nullptr;
    if (veh.valid()) {
        auto it = g_vehStates.find({veh.a, veh.b});
        if (it != g_vehStates.end()) st = &it->second;
    }

    char buf[32];
    if (g_menuTab == 0) {
        // Tab 0: Simple — clean everyday controls
        rows.push_back({
            "Siren",
            g_cachedHasNativeSiren ? "ON (Remove)" : (g_cachedNativeSirenCount > 0 ? "PARTIAL (Rm)" : "OFF - Install"),
            100, -1
        });
        if (g_cfg.siren_volume_pct <= 0) {
            std::snprintf(buf, sizeof(buf), "0%% (Muted)");
        } else {
            std::snprintf(buf, sizeof(buf), "%d%%", g_cfg.siren_volume_pct);
        }
        rows.push_back({"Siren Volume", buf, 323, -1});
        rows.push_back({"Radio-Friendly (Keep Music)", g_cfg.radio_friendly_siren ? "ON" : "OFF", 322, -1});

        const bool strobeOn = st && st->strobeForceOn;
        rows.push_back({"Roof Strobe Lights", strobeOn ? "ON" : "OFF", 101, -1});
        rows.push_back({"Strobe Color", strobeColorName(g_cfg.strobe_color), 102, -1});
        rows.push_back({"Make Way (SirenYield)", g_cfg.yield_enabled ? "ON" : "OFF", 300, -1});
        rows.push_back({"Cops Ignore This Car", g_cfg.ignore_cops_in_siren_car ? "ON" : "OFF", 318, -1});

        std::snprintf(buf, sizeof(buf), "%d%%", g_cfg.ui_opacity_pct);
        rows.push_back({"UI Opacity", buf, 324, -1});
        rows.push_back({"Reset Settings to Default", "Reset", 320, -1});
    } else {
        // Tab 1: Advanced — lightbar slots, offsets, patterns, synth audio, Yield tuning & shops
        rows.push_back({
            g_cachedNativeSirenCount > 0 ? "Unmarked Siren (No Bar)" : "Install Unmarked Siren (No Bar)",
            g_cachedHasNativeSiren ? "ON (Remove)" : (g_cachedNativeSirenCount > 0 ? "PARTIAL (Rm)" : "Install"),
            110, -1
        });
        rows.push_back({
            "Note: Lightbars won't fit non-police cars",
            "Info",
            115, -1
        });

        const auto& bars = vmods::discoverRoofLightbars();
        for (size_t i = 0; i < bars.size(); ++i) {
            bool fitted = false;
            if (st) {
                for (uint32_t fh : st->fittedRoofHashes) {
                    if (fh == bars[i].hash) { fitted = true; break; }
                }
            }
            rows.push_back({
                std::string("Police Slot: ") + bars[i].label,
                fitted ? "FITTED" : "Police Only",
                200 + static_cast<int>(i), static_cast<int>(i)
            });
        }

        rows.push_back({"Remove Siren & Roof Lightbar", "Reset", 109, -1});

        std::snprintf(buf, sizeof(buf), "%+.2f m", g_cfg.bar_offset_z);
        rows.push_back({"Roof Light Height (Z)", buf, 111, -1});
        std::snprintf(buf, sizeof(buf), "%+.2f m", g_cfg.bar_offset_y);
        rows.push_back({"Roof Light Fwd / Back (Y)", buf, 112, -1});
        std::snprintf(buf, sizeof(buf), "%+.2f m", g_cfg.bar_offset_x);
        rows.push_back({"Roof Light Left / Right (X)", buf, 113, -1});
        std::snprintf(buf, sizeof(buf), "%+.2f m", g_cfg.strobe_height_offset);
        rows.push_back({"Glow Offset Above Bar", buf, 106, -1});

        rows.push_back({"Strobe Pattern", strobePatternName(g_cfg.strobe_pattern), 103, -1});
        rows.push_back({"Headlight Wig-Wag & Indicators", g_cfg.strobe_headlights ? "ON" : "OFF", 104, -1});
        rows.push_back({"3D Dynamic Roof Glow", g_cfg.strobe_dynamic_lights ? "ON" : "OFF", 105, -1});

        rows.push_back({"Synth Audio Fallback", g_cfg.synth_audio_fallback ? "AUTO" : "OFF", 107, -1});
        rows.push_back({"Synth Siren Tone", synthToneName(g_cfg.synth_tone), 108, -1});
        rows.push_back({"Keep Radio On w/ Siren", g_cfg.keep_radio_accessible ? "ON" : "OFF", 313, -1});
        rows.push_back({"Duck Siren For Music", g_cfg.duck_siren_for_music ? "ON" : "OFF", 314, -1});
        std::snprintf(buf, sizeof(buf), "%.0f%%", g_cfg.synth_music_volume * 100.0f);
        rows.push_back({"Music Siren Volume", buf, 315, -1});
        std::snprintf(buf, sizeof(buf), "%.0f%%", g_cfg.synth_volume * 100.0f);
        rows.push_back({"Synth Base Volume", buf, 316, -1});
        rows.push_back({"Enable Vehicle Radio Now", "Turn On", 317, -1});

        rows.push_back({"HUD Status Line", g_cfg.yield_hud ? "ON" : "OFF", 301, -1});
        std::snprintf(buf, sizeof(buf), "%.1f s", g_cfg.range_time_s);
        rows.push_back({"Look-Ahead Time", buf, 302, -1});
        std::snprintf(buf, sizeof(buf), "%.1f m", g_cfg.side_shift_m);
        rows.push_back({"Yield Side Shift", buf, 303, -1});
        rows.push_back({"Always Pull Right", g_cfg.always_right ? "ON" : "OFF", 304, -1});
        std::snprintf(buf, sizeof(buf), "%.0f%%", g_cfg.slow_factor * 100.0f);
        rows.push_back({"Same-Dir Slow Factor", buf, 305, -1});
        rows.push_back({"Oncoming Traffic Yields", g_cfg.oncoming ? "ON" : "OFF", 306, -1});
        std::snprintf(buf, sizeof(buf), "%.0f%%", g_cfg.oncoming_slow_factor * 100.0f);
        rows.push_back({"Oncoming Slow Factor", buf, 307, -1});
        rows.push_back({"Cross Traffic Stops (Exp.)", g_cfg.cross_stop ? "ON" : "OFF", 308, -1});
        std::snprintf(buf, sizeof(buf), "%d s", g_cfg.cross_stop_max_s);
        rows.push_back({"Cross Stop Max Wait", buf, 309, -1});

        rows.push_back({"Menu Renderer", g_cfg.use_native_popup ? "Compact Popup" : "In-Game Overlay", 319, -1});
        const int rt = g_rebindTarget.load(std::memory_order_relaxed);
        rows.push_back({"Menu Open Key", rt == 1 ? "Press key..." : vkKeyName(g_cfg.menu_key), 330, -1});
        rows.push_back({"Yield Toggle Key (Ctrl+)", rt == 3 ? "Press key..." : vkKeyName(g_cfg.yield_toggle_key), 332, -1});
        rows.push_back({"Strobe Toggle Key (Shift+)", rt == 2 ? "Press key..." : vkKeyName(g_cfg.strobe_key), 331, -1});
        rows.push_back({"Controller Open Modifier", padModName(g_cfg.pad_menu_mod), 333, -1});
        rows.push_back({"Controller Open Button", padBtnName(g_cfg.pad_menu_btn), 334, -1});
        rows.push_back({"Customs Shops Only Install", g_cfg.customs_only_install ? "ON" : "OFF", 311, -1});
        rows.push_back({"Save Current Spot as Customs", "Add", 312, -1});
        rows.push_back({"Debug Log to ViceHook.log", g_cfg.debug_log ? "ON" : "OFF", 310, -1});
    }

    return rows;
}

void removeSirenFromVehicle(const Vehicle& veh) {
    if (!veh.valid()) {
        showBanner("Get inside a vehicle first");
        return;
    }
    VehicleSirenState& st = getVehState(veh);
    st.strobeForceOn = false;
    st.strobeArmed = false;
    st.previewUntil = 0.0;
    st.stealthApplied = false;
    detachAndDeleteBar(st);
    removeLegacyModSlotRoofBars(veh, st);
    clearVehicleLightOverrides(veh);
    setNativeSirenMuted(veh, false);
    if (g_lastMutedVeh == veh) g_lastMutedVeh = Vehicle{};
    g_lastRadioDuckApplied = false;
    audio::setState(false, g_cfg.synth_tone, g_cfg.synth_volume);
    const char* err = nullptr;
    const int remaining = vmods::removeNativeSiren(veh, st.fittedRoofHashes, &err);
    st.fittedRoofHashes.clear();
    const int restored = vmods::restoreMissingParts(veh, st.originalParts);
    st.originalParts.clear();
    setPoliceStealth(Ped{}, veh, false);
    g_verifyRemoveVeh = veh;
    g_verifyRemoveAt = g_clock + 0.5;
    updateVehicleRoofStatus(veh, true);
    if (err) {
        showBanner(err);
    } else if (remaining == 0) {
        showBanner(restored > 0 ? "Removed & body restored (respawn if horn/radio cached)"
                                : "Siren removed (respawn car if horn/radio cached)", 3.2);
    } else {
        showBanner("Removal queued - checking in 0.5s...", 2.4);
    }
}

void handleMenuAction(const MenuRow& row, int dir, const Vehicle& veh) {
    // dir: 0 = Enter/A, -1 = Left, +1 = Right
    bool configDirty = false;
    switch (row.actionId) {
        case 100: { // Toggle: Install Siren + 3D Roof Strobes, OR remove if already installed
            if (dir != 0) break;
            if (!veh.valid()) { showBanner("Get inside a vehicle first"); break; }
            if (g_cachedNativeSirenCount > 0) {
                removeSirenFromVehicle(veh);
                break;
            }
            if (g_cfg.customs_only_install && g_nearbyShop == nullptr) {
                showBanner("Drive into a Customs mod shop (not Pay 'n' Spray)");
                break;
            }
            VehicleSirenState& st = getVehState(veh);
            if (st.originalParts.empty()) {
                vmods::Info preInfo{};
                if (vmods::inspect(veh, &preInfo)) vmods::readParts(preInfo, &st.originalParts);
            }
            int had = 0;
            const char* err = nullptr;
            int added = vmods::installNativeSiren(veh, &had, &err, !g_cfg.radio_friendly_siren);
            if (added < 0) {
                showBanner(err ? err : "Failed to install siren");
                break;
            }
            detachAndDeleteBar(st);
            removeLegacyModSlotRoofBars(veh, st);
            vmods::restoreMissingParts(veh, st.originalParts);
            st.strobeArmed = true;              // visual 3D roof lights follow horn siren
            st.previewUntil = g_clock + 2.8;    // immediate visual flash preview in Customs shop
            if (g_cfg.keep_radio_accessible) {
                enableVehicleRadio(veh, "install");
                g_radioRetryVeh = veh;
                g_radioRetryAt = g_clock + 0.5;
            }
            updateVehicleRoofStatus(veh, true);
            showBanner(g_cfg.radio_friendly_siren
                           ? "Siren + 3D Strobes ready (radio unlocked!)"
                           : "4-part police siren + 3D Strobes ready!");
            break;
        }
        case 110: { // Toggle: Install Unmarked Siren, OR remove if already installed
            if (dir != 0) break;
            if (!veh.valid()) { showBanner("Get inside a vehicle first"); break; }
            if (g_cachedNativeSirenCount > 0) {
                removeSirenFromVehicle(veh);
                break;
            }
            if (g_cfg.customs_only_install && g_nearbyShop == nullptr) {
                showBanner("Drive into a Customs mod shop (not Pay 'n' Spray)");
                break;
            }
            VehicleSirenState& st = getVehState(veh);
            if (st.originalParts.empty()) {
                vmods::Info preInfo{};
                if (vmods::inspect(veh, &preInfo)) vmods::readParts(preInfo, &st.originalParts);
            }
            int had = 0;
            const char* err = nullptr;
            int added = vmods::installNativeSiren(veh, &had, &err, !g_cfg.radio_friendly_siren);
            if (added < 0) {
                showBanner(err ? err : "Failed to install siren");
                break;
            }
            detachAndDeleteBar(st);
            removeLegacyModSlotRoofBars(veh, st);
            vmods::restoreMissingParts(veh, st.originalParts);
            st.strobeArmed = true;
            st.previewUntil = g_clock + 2.5;
            if (g_cfg.keep_radio_accessible) {
                enableVehicleRadio(veh, "install_unmarked");
                g_radioRetryVeh = veh;
                g_radioRetryAt = g_clock + 0.5;
            }
            updateVehicleRoofStatus(veh, true);
            showBanner(g_cfg.radio_friendly_siren
                           ? "Unmarked siren ready (radio unlocked!)"
                           : "Unmarked 4-part police siren ready!");
            break;
        }
        case 115: { // Info note: physical lightbars won't work on non-police cars
            if (dir != 0) break;
            showBanner("Physical lightbars only fit police cars (use 3D Strobes on normal cars)", 4.0);
            break;
        }
        case 111: { // Bar Height (Z)
            float delta = (dir == 0 ? 0.02f : 0.02f * static_cast<float>(dir));
            g_cfg.bar_offset_z += delta;
            g_cfg.clamp();
            if (veh.valid()) reattachRoofBar(veh, getVehState(veh));
            configDirty = true;
            break;
        }
        case 112: { // Bar Fwd / Back (Y)
            float delta = (dir == 0 ? 0.05f : 0.05f * static_cast<float>(dir));
            g_cfg.bar_offset_y += delta;
            g_cfg.clamp();
            if (veh.valid()) reattachRoofBar(veh, getVehState(veh));
            configDirty = true;
            break;
        }
        case 113: { // Bar Left / Right (X)
            float delta = (dir == 0 ? 0.02f : 0.02f * static_cast<float>(dir));
            g_cfg.bar_offset_x += delta;
            g_cfg.clamp();
            if (veh.valid()) reattachRoofBar(veh, getVehState(veh));
            configDirty = true;
            break;
        }
        case 114: { // Bar Yaw Rotate
            int delta = (dir == 0 ? 90 : 90 * dir);
            g_cfg.bar_yaw_deg = ((g_cfg.bar_yaw_deg + delta) % 360 + 360) % 360;
            if (veh.valid()) reattachRoofBar(veh, getVehState(veh));
            configDirty = true;
            break;
        }
        case 101: { // Toggle Roof Strobe Lights (manual)
            if (!veh.valid()) { showBanner("Get inside a vehicle first"); break; }
            VehicleSirenState& st = getVehState(veh);
            st.strobeForceOn = !st.strobeForceOn;
            st.strobeArmed = true;
            if (!st.strobeForceOn) {
                clearVehicleLightOverrides(veh);
                audio::setState(false, g_cfg.synth_tone, g_cfg.synth_volume);
            }
            showBanner(st.strobeForceOn ? "Roof Strobe ON" : "Roof Strobe OFF", 1.8);
            break;
        }
        case 102: { // Strobe color
            int delta = (dir == 0) ? 1 : dir;
            g_cfg.strobe_color = (g_cfg.strobe_color + delta + 4) % 4;
            configDirty = true;
            break;
        }
        case 103: { // Strobe pattern
            int delta = (dir == 0) ? 1 : dir;
            g_cfg.strobe_pattern = (g_cfg.strobe_pattern + delta + 4) % 4;
            configDirty = true;
            break;
        }
        case 104: g_cfg.strobe_headlights = !g_cfg.strobe_headlights; configDirty = true; break;
        case 105: g_cfg.strobe_dynamic_lights = !g_cfg.strobe_dynamic_lights; configDirty = true; break;
        case 106: {
            float delta = (dir == 0) ? 0.05f : (0.05f * static_cast<float>(dir));
            g_cfg.strobe_height_offset += delta;
            g_cfg.clamp();
            configDirty = true;
            break;
        }
        case 107: g_cfg.synth_audio_fallback = !g_cfg.synth_audio_fallback; configDirty = true; break;
        case 108: {
            int delta = (dir == 0) ? 1 : dir;
            g_cfg.synth_tone = (g_cfg.synth_tone + delta + 3) % 3;
            configDirty = true;
            break;
        }
        case 323: { // Siren Volume (0% mutes native siren; 1-100% plays native & scales synth/duck volume)
            if (dir == 0) {
                g_cfg.siren_volume_pct = (g_cfg.siren_volume_pct == 0) ? 100 : 0;
            } else {
                g_cfg.siren_volume_pct += 5 * dir;
            }
            g_cfg.clamp();
            if (veh.valid()) {
                setNativeSirenMuted(veh, g_cfg.siren_volume_pct == 0);
            }
            if (g_cfg.siren_volume_pct == 0) {
                showBanner("Siren muted (0%)", 1.8);
            }
            configDirty = true;
            break;
        }
        case 324: { // UI Opacity (VODKA 0.8.1 style translucent popup, 40%..100%)
            if (dir == 0) {
                if (g_cfg.ui_opacity_pct < 70) g_cfg.ui_opacity_pct = 70;
                else if (g_cfg.ui_opacity_pct < 82) g_cfg.ui_opacity_pct = 82;
                else if (g_cfg.ui_opacity_pct < 95) g_cfg.ui_opacity_pct = 95;
                else if (g_cfg.ui_opacity_pct < 100) g_cfg.ui_opacity_pct = 100;
                else g_cfg.ui_opacity_pct = 70;
            } else {
                g_cfg.ui_opacity_pct += 5 * dir;
            }
            g_cfg.clamp();
            configDirty = true;
            break;
        }
        case 322: {
            g_cfg.radio_friendly_siren = !g_cfg.radio_friendly_siren;
            configDirty = true;
            showBanner(g_cfg.radio_friendly_siren
                           ? "3-Part Siren ON (keeps car radio unlocked)"
                           : "4-Part Siren ON (full police kit, disables radio)");
            break;
        }
        case 109: { // Remove Siren & Roof Lightbar
            if (dir != 0) break;
            removeSirenFromVehicle(veh);
            break;
        }
        case 300:
            g_cfg.yield_enabled = !g_cfg.yield_enabled;
            if (!g_cfg.yield_enabled) yield::releaseAll(g_cfg);
            configDirty = true;
            break;
        case 301: g_cfg.yield_hud = !g_cfg.yield_hud; configDirty = true; break;
        case 302:
            g_cfg.range_time_s += (dir == 0 ? 0.5f : 0.5f * dir);
            g_cfg.clamp(); configDirty = true;
            break;
        case 303:
            g_cfg.side_shift_m += (dir == 0 ? 0.25f : 0.25f * dir);
            g_cfg.clamp(); configDirty = true;
            break;
        case 304: g_cfg.always_right = !g_cfg.always_right; configDirty = true; break;
        case 305:
            g_cfg.slow_factor += (dir == 0 ? 0.05f : 0.05f * dir);
            g_cfg.clamp(); configDirty = true;
            break;
        case 306: g_cfg.oncoming = !g_cfg.oncoming; configDirty = true; break;
        case 307:
            g_cfg.oncoming_slow_factor += (dir == 0 ? 0.05f : 0.05f * dir);
            g_cfg.clamp(); configDirty = true;
            break;
        case 308: g_cfg.cross_stop = !g_cfg.cross_stop; configDirty = true; break;
        case 309:
            g_cfg.cross_stop_max_s += (dir == 0 ? 1 : dir);
            g_cfg.clamp(); configDirty = true;
            break;
        case 310: g_cfg.debug_log = !g_cfg.debug_log; configDirty = true; break;
        case 311: g_cfg.customs_only_install = !g_cfg.customs_only_install; configDirty = true; break;
        case 312: {
            if (dir != 0) break;
            if (!veh.valid()) { showBanner("Get inside a vehicle first"); break; }
            addCurrentSpotAsExtraShop(veh);
            g_nearbyShop = findNearbyModShop(veh);
            showBanner("Saved current spot as a Customs mod shop!");
            break;
        }
        case 313: g_cfg.keep_radio_accessible = !g_cfg.keep_radio_accessible; configDirty = true; break;
        case 314:
            g_cfg.duck_siren_for_music = !g_cfg.duck_siren_for_music;
            if (!g_cfg.duck_siren_for_music && g_lastMutedVeh.valid()) {
                setNativeSirenMuted(g_lastMutedVeh, false);
                g_lastMutedVeh = Vehicle{};
            }
            configDirty = true;
            break;
        case 315:
            g_cfg.synth_music_volume += (dir == 0 ? 0.02f : 0.02f * static_cast<float>(dir));
            g_cfg.clamp(); configDirty = true;
            break;
        case 316:
            g_cfg.synth_volume += (dir == 0 ? 0.05f : 0.05f * static_cast<float>(dir));
            g_cfg.clamp(); configDirty = true;
            break;
        case 317:
            if (dir != 0) break;
            enableVehicleRadio(veh, "manual");
            showBanner("Vehicle radio enabled! (note: siren parts may mute radio in GTA VI)", 3.2);
            break;
        case 318:
            g_cfg.ignore_cops_in_siren_car = !g_cfg.ignore_cops_in_siren_car;
            configDirty = true;
            break;
        case 319:
            g_cfg.use_native_popup = !g_cfg.use_native_popup;
            if (!g_cfg.use_native_popup) popup::hide();
            logf("[SirenMod] menu: switched renderer to %s",
                 g_cfg.use_native_popup ? "Compact Popup" : "In-Game Overlay");
            configDirty = true;
            break;
        case 330: // Rebind Menu Open Key
            if (dir != 0) break;
            g_rebindCapturedVk.store(0, std::memory_order_release);
            g_rebindTarget.store(1, std::memory_order_release);
            showBanner("Press a new key for Menu Open (Esc to cancel)", 5.0);
            break;
        case 331: // Rebind Strobe Toggle Key (Shift+)
            if (dir != 0) break;
            g_rebindCapturedVk.store(0, std::memory_order_release);
            g_rebindTarget.store(2, std::memory_order_release);
            showBanner("Press a key for Shift+<Key> Strobe toggle (Esc to cancel)", 5.0);
            break;
        case 332: // Rebind Yield Toggle Key (Ctrl+)
            if (dir != 0) break;
            g_rebindCapturedVk.store(0, std::memory_order_release);
            g_rebindTarget.store(3, std::memory_order_release);
            showBanner("Press a key for Ctrl+<Key> SirenYield toggle (Esc to cancel)", 5.0);
            break;
        case 333: { // Controller Open Modifier
            int delta = (dir == 0) ? 1 : dir;
            g_cfg.pad_menu_mod = (g_cfg.pad_menu_mod + delta + 4) % 4;
            configDirty = true;
            break;
        }
        case 334: { // Controller Open Button
            int delta = (dir == 0) ? 1 : dir;
            g_cfg.pad_menu_btn = (g_cfg.pad_menu_btn + delta + 8) % 8;
            configDirty = true;
            break;
        }
        case 320: { // Reset All Settings to Default (restores real cop cruiser siren, turns off synth/duck/HUD)
            if (dir != 0) break;
            g_cfg = Config{};
            input_block::setMenuKeyVk(g_cfg.menu_key);
            if (g_lastMutedVeh.valid()) {
                setNativeSirenMuted(g_lastMutedVeh, false);
                g_lastMutedVeh = Vehicle{};
            }
            if (veh.valid()) {
                setNativeSirenMuted(veh, false);
            }
            g_lastRadioDuckApplied = false;
            audio::setState(false, g_cfg.synth_tone, g_cfg.synth_volume);
            saveConfig(g_cfg, g_iniPath);
            logf("[SirenMod] settings: reset all settings to default (SynthFallback=0, DuckSirenForMusic=0, ShowHud=0, popup=1)");
            showBanner("All settings reset to default (real cop siren restored!)", 3.0);
            break;
        }
        default:
            if (row.barIdx >= 0 && dir == 0) {
                if (!veh.valid()) { showBanner("Get inside a vehicle first"); break; }
                if (g_cfg.customs_only_install && g_nearbyShop == nullptr) {
                    showBanner("Drive into a Customs mod shop (not Pay 'n' Spray)");
                    break;
                }
                const auto& bars = vmods::discoverRoofLightbars();
                if (row.barIdx < static_cast<int>(bars.size())) {
                    const auto& bar = bars[static_cast<size_t>(row.barIdx)];
                    VehicleSirenState& st = getVehState(veh);
                    if (st.originalParts.empty()) {
                        vmods::Info preInfo{};
                        if (vmods::inspect(veh, &preInfo)) vmods::readParts(preInfo, &st.originalParts);
                    }
                    int had = 0;
                    vmods::installNativeSiren(veh, &had, nullptr, !g_cfg.radio_friendly_siren);
                    const char* err = nullptr;
                    const bool barOk = vmods::installRoofLightbar(veh, bar.hash, bar.def, &err);
                    vmods::restoreMissingParts(veh, st.originalParts);
                    st.strobeArmed = true;
                    st.previewUntil = g_clock + 2.8;
                    if (g_cfg.keep_radio_accessible) {
                        enableVehicleRadio(veh, "install_bar");
                        g_radioRetryVeh = veh;
                        g_radioRetryAt = g_clock + 0.5;
                    }
                    if (barOk) {
                        bool exists = false;
                        for (uint32_t fh : st.fittedRoofHashes) if (fh == bar.hash) exists = true;
                        if (!exists) st.fittedRoofHashes.push_back(bar.hash);
                        showBanner(std::string("Warning: ") + bar.label + " only fits police cars (clips on others)", 3.6);
                    } else {
                        showBanner(err ? err : "Roofbar refused; siren + strobes ready");
                    }
                    updateVehicleRoofStatus(veh, true);
                }
            }
            break;
    }

    if (configDirty) {
        saveConfig(g_cfg, g_iniPath);
    }
}

void drawMenu(const Vehicle& veh, const std::vector<MenuRow>& rows) {
    char sub[128];
    if (veh.valid()) {
        std::snprintf(sub, sizeof(sub), "Roof: %s  |  Radio: %s%s",
                      g_cachedHasRoof ? "YES" : "OPEN",
                      g_cfg.radio_friendly_siren ? "UNLOCKED" : "4-PART",
                      g_nearbyShop ? "  |  IN SHOP" : "");
    } else {
        std::snprintf(sub, sizeof(sub), "Get inside a vehicle to customize");
    }

    // Viewport window so long lists never overflow off-screen
    constexpr int kMaxVisible = 13;
    const int totalRows = static_cast<int>(rows.size());
    const int visCount = totalRows < kMaxVisible ? totalRows : kMaxVisible;
    int startIdx = 0;
    if (totalRows > kMaxVisible) {
        startIdx = g_menuSel - (kMaxVisible / 2);
        if (startIdx < 0) startIdx = 0;
        if (startIdx > totalRows - kMaxVisible) startIdx = totalRows - kMaxVisible;
    }

    if (g_cfg.use_native_popup) {
        popup::FrameData fd{};
        fd.title = "SirenMod";
        fd.subtitle = sub;
        if (g_cachedHasNativeSiren) {
            fd.statusBadge = (g_cfg.siren_volume_pct == 0) ? "MUTED" : "SIREN ON";
            fd.statusOn = (g_cfg.siren_volume_pct > 0);
        } else if (g_cachedNativeSirenCount > 0) {
            fd.statusBadge = "PARTIAL";
            fd.statusOn = false;
        } else {
            fd.statusBadge = "READY";
            fd.statusOn = false;
        }
        fd.activeTab = g_menuTab;
        fd.tab0Label = "Simple";
        fd.tab1Label = "Advanced";
        fd.opacityPercent = g_cfg.ui_opacity_pct;
        fd.rows.reserve(static_cast<size_t>(visCount));
        for (int vi = 0; vi < visCount; ++vi) {
            const size_t i = static_cast<size_t>(startIdx + vi);
            fd.rows.push_back({rows[i].label, rows[i].value, static_cast<int>(i) == g_menuSel});
        }
        if (!g_bannerText.empty() && g_clock < g_bannerUntil) {
            fd.toast = g_bannerText;
        }
        char f2[128];
        std::snprintf(f2, sizeof(f2), "PgUp/PgDn/L1/R1: Tab   %s: Close   Ctrl+%s: Yield",
                      vkKeyName(g_cfg.menu_key).c_str(),
                      vkKeyName(g_cfg.yield_toggle_key).c_str());
        fd.footer1 = "Arrows / D-pad: Select    L/R: Adjust    Enter / A: Apply";
        fd.footer2 = f2;
        popup::show(fd);
        return;
    }

    popup::hide();
    if (!g_vh.drawRect || !g_vh.drawText) return;

    const float x = 0.025f;
    const float y = 0.085f;
    const float w = 0.275f;
    const float rowH = 0.029f;
    const float headerH = 0.072f;
    const float tabH = 0.030f;
    const float footerH = 0.044f;
    const float totalH = headerH + tabH + static_cast<float>(visCount) * rowH + footerH;

    // Outer drop panel (high opacity so it reads clearly over bright skies/lighting)
    g_vh.drawRect(x - 0.002f, y - 0.002f, w + 0.004f, totalH + 0.004f, 0x080D1AF0u);
    // Accent bar (Police Red/Blue split)
    g_vh.drawRect(x, y, w * 0.5f, 0.005f, 0xE62828FFu);
    g_vh.drawRect(x + w * 0.5f, y, w * 0.5f, 0.005f, 0x1E6BFFFFu);
    // Header
    g_vh.drawRect(x, y + 0.005f, w, headerH - 0.005f, 0x0D1528F5u);
    g_vh.drawText("MOD SHOP  -  ROOF SIRENS", x + 0.012f, y + 0.014f, 0.022f, 0xFFFFFFFFu, 0);
    g_vh.drawText(sub, x + 0.012f, y + 0.044f, 0.0135f, 0x9FB7E0FFu, 0);

    // Tabs
    const float ty = y + headerH;
    g_vh.drawRect(x, ty, w * 0.5f, tabH, g_menuTab == 0 ? 0x1E4BA8F0u : 0x0C1322E0u);
    g_vh.drawRect(x + w * 0.5f, ty, w * 0.5f, tabH, g_menuTab == 1 ? 0x1E4BA8F0u : 0x0C1322E0u);
    g_vh.drawText("Simple", x + w * 0.25f, ty + 0.007f, 0.015f,
                  g_menuTab == 0 ? 0xFFFFFFFFu : 0x9BB0D4FFu, 1);
    g_vh.drawText("Advanced", x + w * 0.75f, ty + 0.007f, 0.015f,
                  g_menuTab == 1 ? 0xFFFFFFFFu : 0x9BB0D4FFu, 1);

    // Rows
    float ry = ty + tabH;
    for (int vi = 0; vi < visCount; ++vi) {
        const size_t i = static_cast<size_t>(startIdx + vi);
        const bool sel = (static_cast<int>(i) == g_menuSel);
        const uint32_t bg = sel ? 0x2659C2F5u : ((vi % 2 == 0) ? 0x0B1222F0u : 0x10182CF0u);
        g_vh.drawRect(x, ry, w, rowH, bg);
        if (sel) {
            g_vh.drawRect(x, ry, 0.0035f, rowH, 0xFFD24AFFu);
        }
        g_vh.drawText(rows[i].label.c_str(), x + 0.011f, ry + 0.006f, 0.0145f,
                      sel ? 0xFFFFFFFFu : 0xDCE6F7FFu, 0);
        g_vh.drawText(rows[i].value.c_str(), x + w - 0.010f, ry + 0.006f, 0.0145f,
                      sel ? 0xFFE385FFu : 0x7FB3FFFFu, 2);
        ry += rowH;
    }

    // Footer hints
    g_vh.drawRect(x, ry, w, footerH, 0x080D1AF5u);
    g_vh.drawText("Arrows/D-pad/Stick: Select   L/R: Adjust   Enter/X/A: Apply", x + 0.010f, ry + 0.007f, 0.0115f, 0x8BA4CCFFu, 0);
    g_vh.drawText("Q/Tab/L1/R1: Tab   F8/Esc/O/B: Close   Ctrl+J: Yield", x + 0.010f, ry + 0.024f, 0.0115f, 0x8BA4CCFFu, 0);
}

void drawHud(const Vehicle& veh, bool sirenActive) {
    // When native popup menu mode is active, avoid calling ViceHook's fullscreen
    // layered overlay unless the user explicitly enabled ShowHud.
    if (g_cfg.use_native_popup && !g_cfg.yield_hud) return;
    if (!g_vh.drawRect || !g_vh.drawText) return;

    // Banner toast (drawn cleanly above the menu when open)
    if (g_menuOpen && !g_bannerText.empty() && g_clock < g_bannerUntil) {
        const float bx = 0.025f;
        const float by = 0.032f;
        const float bw = 0.275f;
        const float bh = 0.034f;
        g_vh.drawRect(bx, by, bw, bh, 0x0B1222F0u);
        g_vh.drawRect(bx, by, 0.004f, bh, 0x3D8BFFFFu);
        g_vh.drawText(g_bannerText.c_str(), bx + 0.012f, by + 0.008f, 0.0155f, 0xF5F8FFFFu, 0);
    }

    // Mod Shop proximity prompt
    if (!g_menuOpen && g_cfg.modshop_prompt && veh.valid() && g_nearbyShop != nullptr) {
        const float px = 0.025f;
        const float py = 0.895f;
        const float pw = 0.305f;
        const float ph = 0.042f;
        g_vh.drawRect(px, py, pw, ph, 0x0D1426E8u);
        g_vh.drawRect(px, py, 0.004f, ph, 0xFFD24AFFu);
        char line1[96];
        std::snprintf(line1, sizeof(line1), "%s  -  Mod Shop", g_nearbyShop);
        g_vh.drawText(line1, px + 0.012f, py + 0.005f, 0.0135f, 0xFFD86AFFu, 0);
        g_vh.drawText("Press F8 (or RB+Down) for Roof Sirens & Lightbars", px + 0.012f, py + 0.023f, 0.0125f, 0xE6EEFFFFu, 0);
    }

    // SirenYield compact HUD line (hidden while menu is open so it never overlaps the menu bar)
    if (!g_menuOpen && g_cfg.yield_hud && g_cfg.yield_enabled && sirenActive) {
        const yield::Status ys = yield::getStatus();
        char line[128];
        std::snprintf(line, sizeof(line), "Siren: %d near, %d making way, %d stopped",
                      ys.found, ys.moved, ys.halted);
        g_vh.drawText(line, 0.025f, 0.055f, 0.0145f, 0x8CC2FFFFu, 0);
    }
}

void processPadInput() {
    VhPad merged{};
    bool anyPad = false;

    if (g_vh.getPadState) {
        VhPad vhPad{};
        if (g_vh.getPadState(&vhPad)) {
            merged.buttons |= vhPad.buttons;
            if (std::abs(vhPad.thumbLX) > std::abs(merged.thumbLX)) merged.thumbLX = vhPad.thumbLX;
            if (std::abs(vhPad.thumbLY) > std::abs(merged.thumbLY)) merged.thumbLY = vhPad.thumbLY;
            anyPad = true;
        }
    }

    VhPad hid{};
    if (hidpad::getState(&hid)) {
        merged.buttons |= hid.buttons;
        if (std::abs(hid.thumbLX) > std::abs(merged.thumbLX)) merged.thumbLX = hid.thumbLX;
        if (std::abs(hid.thumbLY) > std::abs(merged.thumbLY)) merged.thumbLY = hid.thumbLY;
        anyPad = true;
    }

    if (!anyPad) {
        g_prevPadButtons = 0;
        g_padRepeatDir = 0;
        return;
    }

    const WORD pressed = static_cast<WORD>(merged.buttons & ~g_prevPadButtons);
    g_prevPadButtons = merged.buttons;

    // Custom controller open combo (skip while rebinding keyboard keys)
    if (g_rebindTarget.load(std::memory_order_acquire) == 0) {
        WORD modMask = 0;
        switch (g_cfg.pad_menu_mod) {
            case 0: modMask = kPadRB; break;
            case 1: modMask = kPadLB; break;
            case 2: modMask = static_cast<WORD>(kPadLB | kPadRB); break;
            case 3: modMask = 0; break;
            default: modMask = kPadRB; break;
        }
        WORD btnMask = kPadDpadDown;
        switch (g_cfg.pad_menu_btn) {
            case 0: btnMask = kPadDpadDown; break;
            case 1: btnMask = kPadDpadUp; break;
            case 2: btnMask = kPadDpadLeft; break;
            case 3: btnMask = kPadDpadRight; break;
            case 4: btnMask = kPadY; break;
            case 5: btnMask = kPadX; break;
            case 6: btnMask = kPadStart; break;
            case 7: btnMask = kPadBack; break;
            default: btnMask = kPadDpadDown; break;
        }
        const bool modHeld = (modMask == 0) || ((merged.buttons & modMask) == modMask);
        if (modHeld && (pressed & btnMask)) {
            g_keyMenu.store(true, std::memory_order_relaxed);
            return;
        }
    }
    if (!g_menuOpen) {
        g_padRepeatDir = 0;
        return;
    }

    // D-pad / Left-stick hold-to-repeat navigation
    constexpr SHORT kStickDead = 16000;
    int heldDir = 0;
    if ((merged.buttons & kPadDpadUp) || merged.thumbLY > kStickDead) heldDir = 1;
    else if ((merged.buttons & kPadDpadDown) || merged.thumbLY < -kStickDead) heldDir = 2;
    else if ((merged.buttons & kPadDpadLeft) || merged.thumbLX < -kStickDead) heldDir = 3;
    else if ((merged.buttons & kPadDpadRight) || merged.thumbLX > kStickDead) heldDir = 4;

    if (heldDir != 0) {
        if (heldDir != g_padRepeatDir || g_clock >= g_padNextRepeatAt) {
            const bool first = (heldDir != g_padRepeatDir);
            g_padRepeatDir = heldDir;
            g_padNextRepeatAt = g_clock + (first ? 0.36 : 0.11);
            if (heldDir == 1) g_keyUp.store(true, std::memory_order_relaxed);
            else if (heldDir == 2) g_keyDown.store(true, std::memory_order_relaxed);
            else if (heldDir == 3) g_keyLeft.store(true, std::memory_order_relaxed);
            else if (heldDir == 4) g_keyRight.store(true, std::memory_order_relaxed);
        }
    } else {
        g_padRepeatDir = 0;
    }

    if (pressed & kPadA)  g_keyEnter.store(true, std::memory_order_relaxed);
    if (pressed & kPadB)  g_keyBack.store(true, std::memory_order_relaxed);
    if (pressed & kPadLB) g_keyTabPrev.store(true, std::memory_order_relaxed);
    if (pressed & kPadRB) g_keyTabNext.store(true, std::memory_order_relaxed);
}

void scriptMain() {
    g_iniPath = getIniPath(g_module);
    loadConfig(g_cfg, g_iniPath);
    saveConfig(g_cfg, g_iniPath); // ensure default INI exists for easy editing
    loadExtraShops();
    yield::initGuards(g_iniPath);
    initOptGuards();
    input_block::setMenuKeyVk(g_cfg.menu_key);
    input_block::install();
    hidpad::start();

    if (g_vh.keyboardHandlerRegister) {
        g_vh.keyboardHandlerRegister(onKeyboard);
    }

    logf("[SirenMod] loaded v2.0.0 (game=%u, supported1021=%d, menuKey=%s, yield=Ctrl+%s, strobe=Shift+%s, popup=%d, opacity=%d%%, radioFriendly=%d)",
         g_vh.getGameVersion ? g_vh.getGameVersion() : 0u,
         vmods::isSupportedBuild() ? 1 : 0,
         vkKeyName(g_cfg.menu_key).c_str(),
         vkKeyName(g_cfg.yield_toggle_key).c_str(),
         vkKeyName(g_cfg.strobe_key).c_str(),
         g_cfg.use_native_popup ? 1 : 0,
         g_cfg.ui_opacity_pct,
         g_cfg.radio_friendly_siren ? 1 : 0);

    g_lastTickMs = static_cast<double>(GetTickCount64());

    while (!g_stopRequested.load(std::memory_order_acquire)) {
        const double nowMs = static_cast<double>(GetTickCount64());
        float dt = static_cast<float>((nowMs - g_lastTickMs) * 0.001);
        g_lastTickMs = nowMs;
        if (dt < 0.0f) dt = 0.0f;
        if (dt > 0.25f) dt = 0.25f;
        g_clock += dt;

        processPadInput();

        // Handle live keybind capture result
        const int captured = g_rebindCapturedVk.exchange(0, std::memory_order_acq_rel);
        if (captured != 0) {
            const int target = g_rebindTarget.exchange(0, std::memory_order_acq_rel);
            if (captured < 0) {
                showBanner("Keybind cancelled", 1.6);
            } else if (target == 1) {
                g_cfg.menu_key = captured;
                input_block::setMenuKeyVk(captured);
                saveConfig(g_cfg, g_iniPath);
                logf("[SirenMod] keybind: MenuKey -> %s (VK 0x%02X)", vkKeyName(captured).c_str(), captured);
                showBanner(std::string("Menu Open Key set to ") + vkKeyName(captured), 2.5);
            } else if (target == 2) {
                g_cfg.strobe_key = captured;
                saveConfig(g_cfg, g_iniPath);
                logf("[SirenMod] keybind: StrobeKey -> Shift+%s (VK 0x%02X)", vkKeyName(captured).c_str(), captured);
                showBanner(std::string("Strobe toggle set to Shift+") + vkKeyName(captured), 2.5);
            } else if (target == 3) {
                g_cfg.yield_toggle_key = captured;
                saveConfig(g_cfg, g_iniPath);
                logf("[SirenMod] keybind: YieldKey -> Ctrl+%s (VK 0x%02X)", vkKeyName(captured).c_str(), captured);
                showBanner(std::string("SirenYield toggle set to Ctrl+") + vkKeyName(captured), 2.5);
            }
        }

        // Global hotkeys
        if (g_keyMenu.exchange(false, std::memory_order_relaxed)) {
            if (g_rebindTarget.load(std::memory_order_relaxed) != 0) {
                g_rebindTarget.store(0, std::memory_order_release);
            }
            g_menuOpen = !g_menuOpen;
            if (g_menuOpen) {
                g_hasCachedSirenCheck = false;
            }
            logf("[SirenMod] menu: %s (renderer=%s, tab=%d)",
                 g_menuOpen ? "opened" : "closed",
                 g_cfg.use_native_popup ? "popup" : "overlay",
                 g_menuTab);
        }
        if (g_keyYieldToggle.exchange(false, std::memory_order_relaxed)) {
            g_cfg.yield_enabled = !g_cfg.yield_enabled;
            saveConfig(g_cfg, g_iniPath);
            if (!g_cfg.yield_enabled) yield::releaseAll(g_cfg);
            showBanner(g_cfg.yield_enabled ? "Make Way (SirenYield) ON" : "Make Way (SirenYield) OFF", 2.0);
        }

        const Ped ped = g_vh.nativeExists(natives::PLAYER_PED_ID)
                            ? invoke<Ped>(natives::PLAYER_PED_ID)
                            : Ped{};
        const Vehicle veh = (ped.valid() && g_vh.nativeExists(natives::GET_VEHICLE_PED_IS_USING))
                                ? invoke<Vehicle>(natives::GET_VEHICLE_PED_IS_USING, ped, false)
                                : Vehicle{};

        if (g_keyStrobeToggle.exchange(false, std::memory_order_relaxed)) {
            if (veh.valid()) {
                VehicleSirenState& st = getVehState(veh);
                st.strobeForceOn = !st.strobeForceOn;
                st.strobeArmed = true;
                if (!st.strobeForceOn) {
                    clearVehicleLightOverrides(veh);
                    audio::setState(false, g_cfg.synth_tone, g_cfg.synth_volume);
                }
                showBanner(st.strobeForceOn ? "Roof Strobe ON" : "Roof Strobe OFF", 1.8);
            } else {
                showBanner("Get inside a vehicle first", 1.6);
            }
        }

        // Mod shop proximity scan (every 0.6s)
        if (g_clock >= g_nextShopCheckAt) {
            g_nextShopCheckAt = g_clock + 0.6;
            g_nearbyShop = findNearbyModShop(veh);
        }

        // Determine siren active state (native siren OR manual SirenMod strobe)
        bool nativeSirenOn = false;
        bool nativeAudioOn = false;
        bool manualStrobeOn = false;
        bool strobeArmed = false;
        bool previewActive = false;

        if (veh.valid()) {
            if (g_vh.nativeExists(natives::IS_VEHICLE_SIREN_ON)) {
                nativeSirenOn = invoke<bool>(natives::IS_VEHICLE_SIREN_ON, veh);
            }
            if (g_vh.nativeExists(natives::IS_VEHICLE_SIREN_AUDIO_ON)) {
                nativeAudioOn = invoke<bool>(natives::IS_VEHICLE_SIREN_AUDIO_ON, veh);
            }
            auto it = g_vehStates.find({veh.a, veh.b});
            if (it != g_vehStates.end()) {
                manualStrobeOn = it->second.strobeForceOn;
                strobeArmed = it->second.strobeArmed;
                previewActive = (g_clock < it->second.previewUntil);
            }
        }

        const bool anySirenOn = nativeSirenOn || manualStrobeOn;
        const bool drawStrobe = manualStrobeOn || previewActive || (nativeSirenOn && strobeArmed);

        // Deferred verification after Remove Siren (GTA VI queues mod removals asynchronously)
        if (g_verifyRemoveVeh.valid() && g_clock >= g_verifyRemoveAt) {
            int rem = 0;
            const bool stillHas = vmods::hasNativeSiren(g_verifyRemoveVeh, &rem);
            if (stillHas || rem > 0) {
                logf("[SirenMod] verifyRemove: %d of 4 siren part(s) still present after 0.5s; retrying slot removal", rem);
                std::vector<uint32_t> empty;
                vmods::removeNativeSiren(g_verifyRemoveVeh, empty, nullptr);
                showBanner("Some siren parts still present — respawn car to reset", 3.5);
            } else {
                if (g_vh.nativeExists(natives::SET_VEHICLE_SIREN)) {
                    invoke<void>(natives::SET_VEHICLE_SIREN, g_verifyRemoveVeh, false);
                }
                if (g_vh.nativeExists(natives::SET_VEHICLE_HAS_MUTED_SIRENS)) {
                    invoke<void>(natives::SET_VEHICLE_HAS_MUTED_SIRENS, g_verifyRemoveVeh, false);
                }
                if (g_vh.nativeExists(natives::SET_VEHICLE_EMERGENCY_SIREN_STATE)) {
                    invoke<void>(natives::SET_VEHICLE_EMERGENCY_SIREN_STATE, g_verifyRemoveVeh, 0, 0, 0);
                }
                if (g_cfg.keep_radio_accessible) {
                    enableVehicleRadio(g_verifyRemoveVeh, "post_remove");
                }
                logf("[SirenMod] verifyRemove: all 4 siren parts removed (cleared siren state + post_remove radio)");
                showBanner("Siren removed (respawn car if horn/radio stays cached)", 3.2);
            }
            updateVehicleRoofStatus(g_verifyRemoveVeh, true);
            g_verifyRemoveVeh = Vehicle{};
            g_verifyRemoveAt = 0.0;
        }

        // Refresh cached native-siren status when switching vehicles so police stealth
        // follows whichever car the player is actually driving.
        if (veh != g_cachedCheckVeh) {
            updateVehicleRoofStatus(veh, true);
        }

        // Stealth from cops while driving a siren-modded vehicle so passing police don't aggro
        bool isSirenModdedCar = anySirenOn || strobeArmed || (veh.valid() && veh == g_cachedCheckVeh && g_cachedHasNativeSiren);
        if (veh.valid()) {
            auto itS = g_vehStates.find({veh.a, veh.b});
            if (itS != g_vehStates.end() && itS->second.attachedBarObj.valid()) {
                isSirenModdedCar = true;
            }
        }
        setPoliceStealth(ped, veh, g_cfg.ignore_cops_in_siren_car && veh.valid() && isSirenModdedCar);

        // Apply 3D dynamic roof lights & wig-wag headlights
        applyStrobeFrame(veh, dt, drawStrobe);

        // Deferred radio retry after siren install or activation
        if (g_radioRetryVeh.valid() && g_clock >= g_radioRetryAt) {
            if (veh == g_radioRetryVeh && g_cfg.keep_radio_accessible && !queryIsRadioMusicPlaying()) {
                enableVehicleRadio(veh, "retry");
            }
            g_radioRetryVeh = Vehicle{};
            g_radioRetryAt = 0.0;
        }

        // Radio keep-alive + siren music ducking (checked every 0.35s)
        if (veh.valid() && g_clock >= g_nextRadioCheckAt) {
            g_nextRadioCheckAt = g_clock + 0.35;
            const bool radioNowOn = queryIsRadioMusicPlaying();
            if (!anySirenOn) {
                g_wasMusicOnBeforeSiren = radioNowOn;
                g_musicPlaying = radioNowOn;
            } else {
                if (!g_prevAnySirenOn && g_cfg.keep_radio_accessible && g_wasMusicOnBeforeSiren && !radioNowOn) {
                    enableVehicleRadio(veh, "siren_on");
                    g_radioRetryVeh = veh;
                    g_radioRetryAt = g_clock + 0.5;
                    g_musicPlaying = queryIsRadioMusicPlaying();
                } else {
                    g_musicPlaying = radioNowOn;
                }
            }
            g_prevAnySirenOn = anySirenOn;
        } else if (!veh.valid()) {
            g_musicPlaying = false;
            g_wasMusicOnBeforeSiren = false;
            g_prevAnySirenOn = false;
        }

        // Mute native siren when Siren Volume is 0% OR when ducking for music
        const bool userMutedSiren = (g_cfg.siren_volume_pct <= 0);
        const bool wantDuckNative = anySirenOn && g_cfg.duck_siren_for_music && g_musicPlaying && veh.valid();
        const bool wantMuteNative = (userMutedSiren && veh.valid()) || wantDuckNative;
        if (wantMuteNative != g_lastRadioDuckApplied || (g_lastMutedVeh.valid() && g_lastMutedVeh != veh)) {
            if (g_lastMutedVeh.valid() && g_lastMutedVeh != veh) {
                setNativeSirenMuted(g_lastMutedVeh, false);
                g_lastMutedVeh = Vehicle{};
            }
            if (veh.valid()) {
                setNativeSirenMuted(veh, wantMuteNative);
                if (wantMuteNative) {
                    g_lastMutedVeh = veh;
                    if (wantDuckNative && optGuardBegin(OptGuard::RadioSetVolume, natives::SET_ENTITY_RADIO_VOLUME)) {
                        invoke<bool>(natives::SET_ENTITY_RADIO_VOLUME, veh, 1.0f, true);
                        optGuardOk(OptGuard::RadioSetVolume);
                    }
                } else {
                    g_lastMutedVeh = Vehicle{};
                }
            }
            g_lastRadioDuckApplied = wantMuteNative;
        }

        // Synth siren audio scaled by Siren Volume (0% = silent).
        const float volScale = static_cast<float>(g_cfg.siren_volume_pct) / 100.0f;
        const bool wantQuietDuckSynth = wantDuckNative && (g_cfg.synth_music_volume * volScale) > 0.005f && !g_menuOpen;
        const bool wantNormalSynth = g_cfg.synth_audio_fallback && manualStrobeOn && !nativeAudioOn &&
                                     !(g_cfg.duck_siren_for_music && g_musicPlaying) && !userMutedSiren && !g_menuOpen;
        const bool wantSynth = wantQuietDuckSynth || wantNormalSynth;
        const float activeSynthVol = (wantQuietDuckSynth ? g_cfg.synth_music_volume : g_cfg.synth_volume) * volScale;
        if (wantSynth) {
            audio::start();
        }
        audio::setState(wantSynth, g_cfg.synth_tone, activeSynthVol);

        // Keep arrow/Enter/Backspace/Tab/Esc/F8 keys blocked from vodka.exe while menu is open
        input_block::setMenuBlocking(g_menuOpen);

        // Integrated SirenYield (paused when parked in a mod shop or browsing the menu)
        const bool pausedInShop = g_menuOpen ||
                                  (veh.valid() && g_nearbyShop != nullptr &&
                                   g_vh.nativeExists(natives::GET_ENTITY_SPEED) &&
                                   invoke<float>(natives::GET_ENTITY_SPEED, veh) < 3.0f);
        yield::update(dt, g_cfg, g_iniPath, anySirenOn, pausedInShop, ped, veh);

        // Mod shop Roof Sirens menu
        if (g_menuOpen) {
            if (g_vh.blockGameInput) g_vh.blockGameInput();
            updateVehicleRoofStatus(veh, false);
            std::vector<MenuRow> rows = buildMenuRows(veh);
            if (rows.empty()) g_menuSel = 0;
            else if (g_menuSel >= static_cast<int>(rows.size())) g_menuSel = static_cast<int>(rows.size()) - 1;
            else if (g_menuSel < 0) g_menuSel = 0;

            const bool rebinding = (g_rebindTarget.load(std::memory_order_relaxed) != 0);
            if (rebinding) {
                g_keyUp.store(false, std::memory_order_relaxed);
                g_keyDown.store(false, std::memory_order_relaxed);
                g_keyLeft.store(false, std::memory_order_relaxed);
                g_keyRight.store(false, std::memory_order_relaxed);
                g_keyEnter.store(false, std::memory_order_relaxed);
                g_keyBack.store(false, std::memory_order_relaxed);
                g_keyTabPrev.store(false, std::memory_order_relaxed);
                g_keyTabNext.store(false, std::memory_order_relaxed);
            } else {
                if (g_keyUp.exchange(false, std::memory_order_relaxed) && !rows.empty()) {
                    g_menuSel = (g_menuSel - 1 + static_cast<int>(rows.size())) % static_cast<int>(rows.size());
                }
                if (g_keyDown.exchange(false, std::memory_order_relaxed) && !rows.empty()) {
                    g_menuSel = (g_menuSel + 1) % static_cast<int>(rows.size());
                }
                if (g_keyTabPrev.exchange(false, std::memory_order_relaxed)) {
                    g_menuTab = (g_menuTab + 1) % 2;
                    g_menuSel = 0;
                    rows = buildMenuRows(veh);
                }
                if (g_keyTabNext.exchange(false, std::memory_order_relaxed)) {
                    g_menuTab = (g_menuTab + 1) % 2;
                    g_menuSel = 0;
                    rows = buildMenuRows(veh);
                }
                if (g_keyBack.exchange(false, std::memory_order_relaxed)) {
                    g_menuOpen = false;
                }
                if (g_keyLeft.exchange(false, std::memory_order_relaxed) && !rows.empty()) {
                    handleMenuAction(rows[static_cast<size_t>(g_menuSel)], -1, veh);
                    rows = buildMenuRows(veh);
                }
                if (g_keyRight.exchange(false, std::memory_order_relaxed) && !rows.empty()) {
                    handleMenuAction(rows[static_cast<size_t>(g_menuSel)], +1, veh);
                    rows = buildMenuRows(veh);
                }
                if (g_keyEnter.exchange(false, std::memory_order_relaxed) && !rows.empty()) {
                    handleMenuAction(rows[static_cast<size_t>(g_menuSel)], 0, veh);
                    rows = buildMenuRows(veh);
                }
            }
            if (g_menuOpen) {
                drawMenu(veh, rows);
            }
        } else {
            popup::hide();
            g_rebindTarget.store(0, std::memory_order_release);
            g_rebindCapturedVk.store(0, std::memory_order_release);
            // Clear stale navigation keys when closed
            g_keyUp.store(false, std::memory_order_relaxed);
            g_keyDown.store(false, std::memory_order_relaxed);
            g_keyLeft.store(false, std::memory_order_relaxed);
            g_keyRight.store(false, std::memory_order_relaxed);
            g_keyEnter.store(false, std::memory_order_relaxed);
            g_keyBack.store(false, std::memory_order_relaxed);
            g_keyTabPrev.store(false, std::memory_order_relaxed);
            g_keyTabNext.store(false, std::memory_order_relaxed);
        }

        drawHud(veh, anySirenOn);

        g_vh.scriptWait(0);
    }

    // Clean fiber shutdown
    if (g_lastOverrideVeh.valid()) {
        clearVehicleLightOverrides(g_lastOverrideVeh);
    }
    if (g_lastMutedVeh.valid()) {
        setNativeSirenMuted(g_lastMutedVeh, false);
    }
    setPoliceStealth(Ped{}, Vehicle{}, false);
    for (auto& kv : g_vehStates) {
        detachAndDeleteBar(kv.second);
    }
    yield::releaseAll(g_cfg);
    popup::destroy();
    audio::stop();
    hidpad::stop();
    input_block::remove();
    if (g_vh.keyboardHandlerUnregister) {
        g_vh.keyboardHandlerUnregister(onKeyboard);
    }
}

}  // namespace
}  // namespace sm

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    switch (reason) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hModule);
            sm::g_module = hModule;
            if (sm::g_vh.load()) {
                sm::g_stopRequested.store(false, std::memory_order_release);
                sm::g_vh.scriptRegister(hModule, sm::scriptMain);
            }
            break;
        case DLL_PROCESS_DETACH:
            sm::g_stopRequested.store(true, std::memory_order_release);
            if (lpReserved == nullptr) {
                // Dynamic unload / hot reload: clean up cleanly without risking exit deadlock
                sm::audio::stop();
                sm::hidpad::stop();
                sm::input_block::remove();
                if (sm::g_vh.keyboardHandlerUnregister) {
                    sm::g_vh.keyboardHandlerUnregister(sm::onKeyboard);
                }
                if (sm::g_vh.scriptUnregister) {
                    sm::g_vh.scriptUnregister(hModule);
                }
            }
            break;
    }
    return TRUE;
}
