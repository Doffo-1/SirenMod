// SirenMod - INI configuration, crash-guard persistence, and shared enums.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace sm {

enum class StrobeColor : int {
    RedBlue = 0,
    BlueBlue = 1,
    RedWhite = 2,
    Amber = 3,
    Count = 4
};

enum class StrobePattern : int {
    Alternating = 0,
    DoubleFlash = 1,
    WigWag = 2,
    Sweep = 3,
    Count = 4
};

enum class SynthTone : int {
    Wail = 0,
    Yelp = 1,
    Phaser = 2,
    Count = 3
};

struct Config {
    // Controls (VK codes + controller combo indices)
    int menu_key = VK_F8;              // Open/close SirenMod menu
    int strobe_key = 'J';              // Shift + <key> toggles roof strobe lights
    int yield_toggle_key = 'J';        // Ctrl + <key> toggles SirenYield (Make Way)
    int pad_menu_mod = 0;              // 0=R1/RB, 1=L1/LB, 2=L1+R1, 3=None
    int pad_menu_btn = 0;              // 0=D-pad Down, 1=Up, 2=Left, 3=Right, 4=Tri/Y, 5=Sq/X, 6=Opt/Start, 7=Share/Back
    int horn_airhorn_enabled = 0;      // Optional synth airhorn on hold when synth siren active

    // Default roof siren lightbar look
    int strobe_color = static_cast<int>(StrobeColor::RedBlue);
    int strobe_pattern = static_cast<int>(StrobePattern::Alternating);
    bool strobe_headlights = true;     // Wig-wag fullbeams & alternating indicators
    bool strobe_dynamic_lights = true; // 3D DRAW_LIGHT_WITH_RANGE roof glow
    float strobe_range = 14.0f;        // metres
    float strobe_intensity = 2.8f;     // light brightness
    float strobe_height_offset = 0.16f;// extra metres above bar mount Z for 3D glow
    float bar_offset_x = 0.00f;        // Roof-mounted lightbar left/right offset (m)
    float bar_offset_y = -0.10f;       // Roof-mounted lightbar forward/back offset (m)
    float bar_offset_z = 0.72f;        // Roof-mounted lightbar height above vehicle origin (m)
    int bar_yaw_deg = 0;               // 0, 90, 180, 270 degrees (adjust if a model faces sideways)
    bool ignore_cops_in_siren_car = true; // Stop cops chasing you just for driving a siren-modded car

    // Audio fallback & radio music ducking
    // Default OFF so the real GTA VI police-car siren always plays (never replaced by synth).
    bool synth_audio_fallback = false;
    bool radio_friendly_siren = true;  // Install siren parts 2-4 only (skips 0x4FD248B1 which disables car radio)
    bool keep_radio_accessible = true; // Keep car radio available/on when siren is installed/active
    bool duck_siren_for_music = false; // Optional: mute native siren & play quiet synth while music plays
    int synth_tone = static_cast<int>(SynthTone::Wail);
    int siren_volume_pct = 100;        // 0% mutes siren; 1-100% plays native siren & scales synth volume
    float synth_volume = 0.22f;        // Normal synth siren volume (0.0 .. 0.8)
    float synth_music_volume = 0.06f;  // Quiet ducked siren volume while music is playing (0.0 = silent)

    // Mod Shop integration
    bool use_native_popup = true;      // Compact Win32 popup menu (avoids ViceHook fullscreen overlay black-screen w/ FG)
    int ui_opacity_pct = 82;           // Popup window opacity (40% .. 100%, VODKA 0.8.1 translucent style)
    bool modshop_prompt = true;        // Show "[F8] Roof Sirens" hint at Customs mod shops only (not Pay 'n' Spray)
    bool customs_only_install = false; // If true, only allow fitting sirens/lightbars inside a Customs shop
    float modshop_radius_m = 35.0f;

    // Integrated SirenYield (Make Way) settings
    bool yield_enabled = true;
    bool yield_hud = false;            // Off by default so no debug text shows on screen while driving
    float scan_interval_s = 0.45f;
    float range_time_s = 3.0f;
    float range_min_m = 25.0f;
    float range_max_m = 55.0f;
    float range_behind_m = 6.0f;
    float lane_half_width_m = 7.0f;
    float same_direction_dot = 0.30f;
    float min_player_speed_mps = 2.0f;
    float side_shift_m = 2.5f;
    bool always_right = false;
    float in_front_m = 1.5f;
    float side_keep_s = 15.0f;
    float look_ahead_s = 1.6f;
    float look_ahead_min_m = 15.0f;
    float look_ahead_max_m = 30.0f;
    float slow_factor = 0.60f;
    float slow_min_mps = 6.0f;
    float passed_m = 8.0f;
    float make_way_max_s = 10.0f;
    float cooldown_s = 4.0f;
    uint32_t wander_flags = 0x104083u;
    float wander_min_mps = 10.0f;
    bool oncoming = true;
    float oncoming_dot = -0.30f;
    float oncoming_slow_factor = 0.30f;
    float oncoming_min_mps = 3.0f;
    bool cross_stop = false;
    float cross_min_lat = 0.50f;
    float cross_side_max_m = 40.0f;
    float cross_clear_m = 4.0f;
    int cross_stop_max_s = 8;
    float cross_passed_m = 3.0f;
    bool debug_log = false;

    void clamp() {
        auto clampf = [](float v, float lo, float hi) {
            return v < lo ? lo : (v > hi ? hi : v);
        };
        auto clampi = [](int v, int lo, int hi) {
            return v < lo ? lo : (v > hi ? hi : v);
        };
        menu_key = clampi(menu_key, 0x08, 0xFE);
        strobe_key = clampi(strobe_key, 0x08, 0xFE);
        yield_toggle_key = clampi(yield_toggle_key, 0x08, 0xFE);
        pad_menu_mod = clampi(pad_menu_mod, 0, 3);
        pad_menu_btn = clampi(pad_menu_btn, 0, 7);
        strobe_color = clampi(strobe_color, 0, static_cast<int>(StrobeColor::Count) - 1);
        strobe_pattern = clampi(strobe_pattern, 0, static_cast<int>(StrobePattern::Count) - 1);
        synth_tone = clampi(synth_tone, 0, static_cast<int>(SynthTone::Count) - 1);
        strobe_range = clampf(strobe_range, 4.0f, 35.0f);
        strobe_intensity = clampf(strobe_intensity, 0.3f, 8.0f);
        strobe_height_offset = clampf(strobe_height_offset, -0.5f, 1.5f);
        bar_offset_x = clampf(bar_offset_x, -1.0f, 1.0f);
        bar_offset_y = clampf(bar_offset_y, -2.5f, 2.5f);
        bar_offset_z = clampf(bar_offset_z, -0.5f, 2.5f);
        bar_yaw_deg = ((bar_yaw_deg % 360) + 360) % 360;
        bar_yaw_deg = (bar_yaw_deg / 90) * 90;
        siren_volume_pct = clampi(siren_volume_pct, 0, 100);
        synth_volume = clampf(synth_volume, 0.0f, 0.8f);
        synth_music_volume = clampf(synth_music_volume, 0.0f, 0.4f);
        ui_opacity_pct = clampi(ui_opacity_pct, 40, 100);
        modshop_radius_m = clampf(modshop_radius_m, 10.0f, 60.0f);

        scan_interval_s = clampf(scan_interval_s, 0.15f, 2.0f);
        range_time_s = clampf(range_time_s, 1.0f, 8.0f);
        range_min_m = clampf(range_min_m, 10.0f, 60.0f);
        range_max_m = clampf(range_max_m, range_min_m, 80.0f);
        range_behind_m = clampf(range_behind_m, 0.0f, 20.0f);
        lane_half_width_m = clampf(lane_half_width_m, 3.0f, 16.0f);
        same_direction_dot = clampf(same_direction_dot, 0.05f, 0.90f);
        min_player_speed_mps = clampf(min_player_speed_mps, 0.5f, 15.0f);
        side_shift_m = clampf(side_shift_m, 1.0f, 6.0f);
        in_front_m = clampf(in_front_m, 0.0f, 5.0f);
        side_keep_s = clampf(side_keep_s, 3.0f, 40.0f);
        look_ahead_s = clampf(look_ahead_s, 0.5f, 4.0f);
        look_ahead_min_m = clampf(look_ahead_min_m, 5.0f, 40.0f);
        look_ahead_max_m = clampf(look_ahead_max_m, look_ahead_min_m, 60.0f);
        slow_factor = clampf(slow_factor, 0.1f, 1.0f);
        slow_min_mps = clampf(slow_min_mps, 1.0f, 20.0f);
        passed_m = clampf(passed_m, 2.0f, 25.0f);
        make_way_max_s = clampf(make_way_max_s, 2.0f, 30.0f);
        cooldown_s = clampf(cooldown_s, 0.5f, 15.0f);
        wander_min_mps = clampf(wander_min_mps, 2.0f, 30.0f);
        oncoming_dot = clampf(oncoming_dot, -0.95f, -0.05f);
        oncoming_slow_factor = clampf(oncoming_slow_factor, 0.05f, 1.0f);
        oncoming_min_mps = clampf(oncoming_min_mps, 1.0f, 15.0f);
        cross_min_lat = clampf(cross_min_lat, 0.15f, 0.95f);
        cross_side_max_m = clampf(cross_side_max_m, 10.0f, 65.0f);
        cross_clear_m = clampf(cross_clear_m, 1.0f, 15.0f);
        cross_stop_max_s = clampi(cross_stop_max_s, 2, 20);
        cross_passed_m = clampf(cross_passed_m, 1.0f, 15.0f);
    }
};

inline std::string getIniPath(HMODULE mod) {
    char path[MAX_PATH] = {};
    if (GetModuleFileNameA(mod, path, MAX_PATH) == 0) {
        char full[MAX_PATH] = {};
        if (GetFullPathNameA("mods\\SirenMod.ini", MAX_PATH, full, nullptr) > 0) {
            return std::string(full);
        }
        return "mods\\SirenMod.ini";
    }
    char* slash = std::strrchr(path, '\\');
    if (slash) {
        *(slash + 1) = '\0';
        return std::string(path) + "SirenMod.ini";
    }
    char full[MAX_PATH] = {};
    if (GetFullPathNameA("SirenMod.ini", MAX_PATH, full, nullptr) > 0) {
        return std::string(full);
    }
    return "SirenMod.ini";
}

namespace ini_detail {
inline int readInt(const char* path, const char* sec, const char* key, int def) {
    return static_cast<int>(GetPrivateProfileIntA(sec, key, def, path));
}
inline bool readBool(const char* path, const char* sec, const char* key, bool def) {
    return readInt(path, sec, key, def ? 1 : 0) != 0;
}
inline float readFloat(const char* path, const char* sec, const char* key, float def) {
    char defBuf[64], buf[64];
    std::snprintf(defBuf, sizeof(defBuf), "%.4f", def);
    GetPrivateProfileStringA(sec, key, defBuf, buf, sizeof(buf), path);
    char* end = nullptr;
    float v = std::strtof(buf, &end);
    return (end != buf) ? v : def;
}
inline void writeInt(const char* path, const char* sec, const char* key, int v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    WritePrivateProfileStringA(sec, key, buf, path);
}
inline void writeFloat(const char* path, const char* sec, const char* key, float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    WritePrivateProfileStringA(sec, key, buf, path);
}
inline void writeBool(const char* path, const char* sec, const char* key, bool v) {
    WritePrivateProfileStringA(sec, key, v ? "1" : "0", path);
}
inline std::string readString(const char* path, const char* sec, const char* key, const char* def) {
    char buf[128] = {};
    GetPrivateProfileStringA(sec, key, def, buf, sizeof(buf), path);
    return std::string(buf);
}
inline void writeString(const char* path, const char* sec, const char* key, const char* val) {
    WritePrivateProfileStringA(sec, key, val, path);
}
}  // namespace ini_detail

inline void loadConfig(Config& cfg, const std::string& path) {
    const char* p = path.c_str();
    cfg.menu_key = ini_detail::readInt(p, "Controls", "MenuKeyVK", cfg.menu_key);
    cfg.strobe_key = ini_detail::readInt(p, "Controls", "StrobeShiftKeyVK", cfg.strobe_key);
    cfg.yield_toggle_key = ini_detail::readInt(p, "Controls", "YieldToggleCtrlKeyVK", cfg.yield_toggle_key);
    cfg.pad_menu_mod = ini_detail::readInt(p, "Controls", "PadMenuMod", cfg.pad_menu_mod);
    cfg.pad_menu_btn = ini_detail::readInt(p, "Controls", "PadMenuBtn", cfg.pad_menu_btn);

    cfg.strobe_color = ini_detail::readInt(p, "Lights", "StrobeColor", cfg.strobe_color);
    cfg.strobe_pattern = ini_detail::readInt(p, "Lights", "StrobePattern", cfg.strobe_pattern);
    cfg.strobe_headlights = ini_detail::readBool(p, "Lights", "HeadlightWigWag", cfg.strobe_headlights);
    cfg.strobe_dynamic_lights = ini_detail::readBool(p, "Lights", "DynamicRoofLights", cfg.strobe_dynamic_lights);
    cfg.strobe_range = ini_detail::readFloat(p, "Lights", "RangeM", cfg.strobe_range);
    cfg.strobe_intensity = ini_detail::readFloat(p, "Lights", "Intensity", cfg.strobe_intensity);
    cfg.strobe_height_offset = ini_detail::readFloat(p, "Lights", "HeightOffsetM", cfg.strobe_height_offset);
    cfg.bar_offset_x = ini_detail::readFloat(p, "Lights", "BarOffsetX", cfg.bar_offset_x);
    cfg.bar_offset_y = ini_detail::readFloat(p, "Lights", "BarOffsetY", cfg.bar_offset_y);
    cfg.bar_offset_z = ini_detail::readFloat(p, "Lights", "BarOffsetZ", cfg.bar_offset_z);
    cfg.bar_yaw_deg = ini_detail::readInt(p, "Lights", "BarYawDeg", cfg.bar_yaw_deg);
    cfg.ignore_cops_in_siren_car = ini_detail::readBool(p, "Stealth", "IgnoreCopsInSirenCar", cfg.ignore_cops_in_siren_car);

    cfg.synth_audio_fallback = ini_detail::readBool(p, "Audio", "SynthFallback", cfg.synth_audio_fallback);
    cfg.radio_friendly_siren = ini_detail::readBool(p, "Audio", "RadioFriendlySiren", cfg.radio_friendly_siren);
    cfg.keep_radio_accessible = ini_detail::readBool(p, "Audio", "KeepRadioAccessible", cfg.keep_radio_accessible);
    cfg.duck_siren_for_music = ini_detail::readBool(p, "Audio", "DuckSirenForMusic", cfg.duck_siren_for_music);
    cfg.synth_tone = ini_detail::readInt(p, "Audio", "SynthTone", cfg.synth_tone);
    cfg.siren_volume_pct = ini_detail::readInt(p, "Audio", "SirenVolumePct", cfg.siren_volume_pct);
    cfg.synth_volume = ini_detail::readFloat(p, "Audio", "SynthVolume", cfg.synth_volume);
    cfg.synth_music_volume = ini_detail::readFloat(p, "Audio", "SynthMusicVolume", cfg.synth_music_volume);

    cfg.use_native_popup = ini_detail::readBool(p, "UI", "UseNativePopup", cfg.use_native_popup);
    cfg.ui_opacity_pct = ini_detail::readInt(p, "UI", "OpacityPct", cfg.ui_opacity_pct);
    cfg.modshop_prompt = ini_detail::readBool(p, "ModShop", "ShowPrompt", cfg.modshop_prompt);
    cfg.customs_only_install = ini_detail::readBool(p, "ModShop", "CustomsOnlyInstall", cfg.customs_only_install);
    cfg.modshop_radius_m = ini_detail::readFloat(p, "ModShop", "PromptRadiusM", cfg.modshop_radius_m);

    cfg.yield_enabled = ini_detail::readBool(p, "SirenYield", "Enabled", cfg.yield_enabled);
    cfg.yield_hud = ini_detail::readBool(p, "SirenYield", "ShowHud", cfg.yield_hud);
    cfg.scan_interval_s = ini_detail::readFloat(p, "SirenYield", "ScanIntervalS", cfg.scan_interval_s);
    cfg.range_time_s = ini_detail::readFloat(p, "SirenYield", "RangeTimeS", cfg.range_time_s);
    cfg.range_min_m = ini_detail::readFloat(p, "SirenYield", "RangeMinM", cfg.range_min_m);
    cfg.range_max_m = ini_detail::readFloat(p, "SirenYield", "RangeMaxM", cfg.range_max_m);
    cfg.side_shift_m = ini_detail::readFloat(p, "SirenYield", "SideShiftM", cfg.side_shift_m);
    cfg.always_right = ini_detail::readBool(p, "SirenYield", "AlwaysRight", cfg.always_right);
    cfg.slow_factor = ini_detail::readFloat(p, "SirenYield", "SlowFactor", cfg.slow_factor);
    cfg.oncoming = ini_detail::readBool(p, "SirenYield", "Oncoming", cfg.oncoming);
    cfg.oncoming_slow_factor = ini_detail::readFloat(p, "SirenYield", "OncomingSlowFactor", cfg.oncoming_slow_factor);
    cfg.cross_stop = ini_detail::readBool(p, "SirenYield", "CrossStop", cfg.cross_stop);
    cfg.cross_side_max_m = ini_detail::readFloat(p, "SirenYield", "CrossSideMaxM", cfg.cross_side_max_m);
    cfg.cross_stop_max_s = ini_detail::readInt(p, "SirenYield", "CrossStopMaxS", cfg.cross_stop_max_s);
    cfg.cooldown_s = ini_detail::readFloat(p, "SirenYield", "CooldownS", cfg.cooldown_s);
    cfg.debug_log = ini_detail::readBool(p, "SirenYield", "DebugLog", cfg.debug_log);

    cfg.clamp();
}

inline void saveConfig(const Config& cfg, const std::string& path) {
    const char* p = path.c_str();
    ini_detail::writeInt(p, "Controls", "MenuKeyVK", cfg.menu_key);
    ini_detail::writeInt(p, "Controls", "StrobeShiftKeyVK", cfg.strobe_key);
    ini_detail::writeInt(p, "Controls", "YieldToggleCtrlKeyVK", cfg.yield_toggle_key);
    ini_detail::writeInt(p, "Controls", "PadMenuMod", cfg.pad_menu_mod);
    ini_detail::writeInt(p, "Controls", "PadMenuBtn", cfg.pad_menu_btn);

    ini_detail::writeInt(p, "Lights", "StrobeColor", cfg.strobe_color);
    ini_detail::writeInt(p, "Lights", "StrobePattern", cfg.strobe_pattern);
    ini_detail::writeBool(p, "Lights", "HeadlightWigWag", cfg.strobe_headlights);
    ini_detail::writeBool(p, "Lights", "DynamicRoofLights", cfg.strobe_dynamic_lights);
    ini_detail::writeFloat(p, "Lights", "RangeM", cfg.strobe_range);
    ini_detail::writeFloat(p, "Lights", "Intensity", cfg.strobe_intensity);
    ini_detail::writeFloat(p, "Lights", "HeightOffsetM", cfg.strobe_height_offset);
    ini_detail::writeFloat(p, "Lights", "BarOffsetX", cfg.bar_offset_x);
    ini_detail::writeFloat(p, "Lights", "BarOffsetY", cfg.bar_offset_y);
    ini_detail::writeFloat(p, "Lights", "BarOffsetZ", cfg.bar_offset_z);
    ini_detail::writeInt(p, "Lights", "BarYawDeg", cfg.bar_yaw_deg);
    ini_detail::writeBool(p, "Stealth", "IgnoreCopsInSirenCar", cfg.ignore_cops_in_siren_car);

    ini_detail::writeBool(p, "Audio", "SynthFallback", cfg.synth_audio_fallback);
    ini_detail::writeBool(p, "Audio", "RadioFriendlySiren", cfg.radio_friendly_siren);
    ini_detail::writeBool(p, "Audio", "KeepRadioAccessible", cfg.keep_radio_accessible);
    ini_detail::writeBool(p, "Audio", "DuckSirenForMusic", cfg.duck_siren_for_music);
    ini_detail::writeInt(p, "Audio", "SynthTone", cfg.synth_tone);
    ini_detail::writeInt(p, "Audio", "SirenVolumePct", cfg.siren_volume_pct);
    ini_detail::writeFloat(p, "Audio", "SynthVolume", cfg.synth_volume);
    ini_detail::writeFloat(p, "Audio", "SynthMusicVolume", cfg.synth_music_volume);

    ini_detail::writeBool(p, "UI", "UseNativePopup", cfg.use_native_popup);
    ini_detail::writeInt(p, "UI", "OpacityPct", cfg.ui_opacity_pct);
    ini_detail::writeBool(p, "ModShop", "ShowPrompt", cfg.modshop_prompt);
    ini_detail::writeBool(p, "ModShop", "CustomsOnlyInstall", cfg.customs_only_install);
    ini_detail::writeFloat(p, "ModShop", "PromptRadiusM", cfg.modshop_radius_m);

    ini_detail::writeBool(p, "SirenYield", "Enabled", cfg.yield_enabled);
    ini_detail::writeBool(p, "SirenYield", "ShowHud", cfg.yield_hud);
    ini_detail::writeFloat(p, "SirenYield", "ScanIntervalS", cfg.scan_interval_s);
    ini_detail::writeFloat(p, "SirenYield", "RangeTimeS", cfg.range_time_s);
    ini_detail::writeFloat(p, "SirenYield", "RangeMinM", cfg.range_min_m);
    ini_detail::writeFloat(p, "SirenYield", "RangeMaxM", cfg.range_max_m);
    ini_detail::writeFloat(p, "SirenYield", "SideShiftM", cfg.side_shift_m);
    ini_detail::writeBool(p, "SirenYield", "AlwaysRight", cfg.always_right);
    ini_detail::writeFloat(p, "SirenYield", "SlowFactor", cfg.slow_factor);
    ini_detail::writeBool(p, "SirenYield", "Oncoming", cfg.oncoming);
    ini_detail::writeFloat(p, "SirenYield", "OncomingSlowFactor", cfg.oncoming_slow_factor);
    ini_detail::writeBool(p, "SirenYield", "CrossStop", cfg.cross_stop);
    ini_detail::writeFloat(p, "SirenYield", "CrossSideMaxM", cfg.cross_side_max_m);
    ini_detail::writeInt(p, "SirenYield", "CrossStopMaxS", cfg.cross_stop_max_s);
    ini_detail::writeFloat(p, "SirenYield", "CooldownS", cfg.cooldown_s);
    ini_detail::writeBool(p, "SirenYield", "DebugLog", cfg.debug_log);
}

inline const char* strobeColorName(int idx) {
    switch (static_cast<StrobeColor>(idx)) {
        case StrobeColor::RedBlue:  return "Red / Blue (Police)";
        case StrobeColor::BlueBlue: return "Blue / Blue (Patrol)";
        case StrobeColor::RedWhite: return "Red / White (Rescue)";
        case StrobeColor::Amber:    return "Amber / Amber (Utility)";
        default:                    return "Red / Blue";
    }
}

inline const char* strobePatternName(int idx) {
    switch (static_cast<StrobePattern>(idx)) {
        case StrobePattern::Alternating: return "Alternating";
        case StrobePattern::DoubleFlash: return "Double-Flash";
        case StrobePattern::WigWag:      return "Wig-Wag";
        case StrobePattern::Sweep:       return "Sweep";
        default:                         return "Alternating";
    }
}

inline const char* synthToneName(int idx) {
    switch (static_cast<SynthTone>(idx)) {
        case SynthTone::Wail:   return "Wail";
        case SynthTone::Yelp:   return "Yelp";
        case SynthTone::Phaser: return "Phaser";
        default:                return "Wail";
    }
}

inline const char* padModName(int idx) {
    switch (idx) {
        case 0:  return "R1 / RB";
        case 1:  return "L1 / LB";
        case 2:  return "L1 + R1";
        case 3:  return "None";
        default: return "R1 / RB";
    }
}

inline const char* padBtnName(int idx) {
    switch (idx) {
        case 0:  return "D-pad Down";
        case 1:  return "D-pad Up";
        case 2:  return "D-pad Left";
        case 3:  return "D-pad Right";
        case 4:  return "Tri / Y";
        case 5:  return "Sq / X";
        case 6:  return "Opt / Start";
        case 7:  return "Share / Back";
        default: return "D-pad Down";
    }
}

inline std::string vkKeyName(int vk) {
    if (vk >= 'A' && vk <= 'Z') {
        return std::string(1, static_cast<char>(vk));
    }
    if (vk >= '0' && vk <= '9') {
        return std::string(1, static_cast<char>(vk));
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        return std::string("F") + std::to_string(vk - VK_F1 + 1);
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        return std::string("Num ") + std::to_string(vk - VK_NUMPAD0);
    }
    switch (vk) {
        case VK_HOME:      return "Home";
        case VK_END:       return "End";
        case VK_DELETE:    return "Delete";
        case VK_PRIOR:     return "PgUp";
        case VK_NEXT:      return "PgDn";
        case VK_TAB:       return "Tab";
        case VK_SPACE:     return "Space";
        case VK_CAPITAL:   return "CapsLock";
        case VK_PAUSE:     return "Pause";
        case VK_SCROLL:    return "ScrollLk";
        case VK_OEM_4:     return "[";
        case VK_OEM_6:     return "]";
        case VK_OEM_5:     return "\\";
        case VK_OEM_1:     return ";";
        case VK_OEM_7:     return "'";
        case VK_OEM_COMMA: return ",";
        case VK_OEM_PERIOD:return ".";
        case VK_OEM_2:     return "/";
        case VK_OEM_MINUS: return "-";
        case VK_OEM_PLUS:  return "=";
        case VK_MULTIPLY:  return "Num *";
        case VK_ADD:       return "Num +";
        case VK_SUBTRACT:  return "Num -";
        case VK_DIVIDE:    return "Num /";
        case VK_DECIMAL:   return "Num .";
        default: {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "VK 0x%02X", vk & 0xFF);
            return std::string(buf);
        }
    }
}

}  // namespace sm
