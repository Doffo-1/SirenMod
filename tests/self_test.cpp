// SirenMod self-test suite (runs standalone outside the game).
#include "../config.h"
#include "../dualsense_hid.h"
#include "../input_block.h"
#include "../siren_audio.h"
#include "../siren_yield.h"
#include "../vh_api.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace sm {
ViceHookApi g_vh{};
}

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "[FAIL] %s (line %d)\n", msg, __LINE__); \
        ++g_failures; \
    } else { \
        std::printf("[PASS] %s\n", msg); \
    } \
} while (0)

static bool nearf(float a, float b, float eps = 0.01f) {
    return std::fabs(a - b) <= eps;
}

int main() {
    // 1. ABI struct sizes
    CHECK(sizeof(sm::Entity) == 16, "Entity size is 16 bytes");
    CHECK(sizeof(sm::Vector3) == 16, "Vector3 size is 16 bytes");
    CHECK(sizeof(sm::VhPad) == 12, "VhPad size is 12 bytes");

    // 2. JOAAT hash verification against GTA VI 1.0.2.1 verified hashes
    CHECK(sm::joaat("roof") == 0xBC96A7E5u, "joaat('roof') matches 0xBC96A7E5");
    CHECK(sm::joaat("convertible_roof") == 0xA67FA144u, "joaat('convertible_roof') matches 0xA67FA144");
    CHECK(sm::joaat("cmn_siren_roofbar1_02") == 0xB7EC0DD7u, "joaat('cmn_siren_roofbar1_02') matches 0xB7EC0DD7");
    CHECK(sm::joaat("police") == 0x79FBB0C5u, "joaat('police') matches 0x79FBB0C5");
    CHECK(sm::joaat("ROOF") == 0xBC96A7E5u, "joaat is case-insensitive");
    CHECK(sm::mm3_64("lowline") == 0xE72C86983FEF4C16ull, "mm3_64('lowline') matches GTA VI key");
    CHECK(sm::mm3_64("stanierg2") == 0xBF0A70C52349C98Full, "mm3_64('stanierg2') matches GTA VI key");
    CHECK(sm::mm3_64("buffalo6") == 0x006FB8715D528CAEull, "mm3_64('buffalo6') matches GTA VI key");
    CHECK(sm::mm3_64("COQUETTE4") == 0x96F79E5E3405B7E9ull, "mm3_64 is case-insensitive");

    // 3. Config clamp & INI round-trip
    {
        sm::Config cfg;
        cfg.strobe_color = 99;
        cfg.strobe_pattern = -5;
        cfg.strobe_range = 999.0f;
        cfg.synth_volume = 5.0f;
        cfg.range_min_m = 40.0f;
        cfg.range_max_m = 10.0f;
        cfg.clamp();
        CHECK(cfg.strobe_color == static_cast<int>(sm::StrobeColor::Count) - 1, "clamp strobe_color max");
        CHECK(cfg.strobe_pattern == 0, "clamp strobe_pattern min");
        CHECK(nearf(cfg.strobe_range, 35.0f), "clamp strobe_range max");
        CHECK(nearf(cfg.synth_volume, 0.8f), "clamp synth_volume max");
        CHECK(cfg.range_max_m >= cfg.range_min_m, "clamp range_max >= range_min");

        char cwd[MAX_PATH] = {};
        GetCurrentDirectoryA(MAX_PATH, cwd);
        const std::string tmpIni = std::string(cwd) + "\\test_sirenmod.ini";
        DeleteFileA(tmpIni.c_str());
        sm::Config out;
        out.strobe_color = 2;
        out.strobe_pattern = 3;
        out.side_shift_m = 3.25f;
        out.cross_stop = true;
        out.yield_enabled = false;
        out.keep_radio_accessible = false;
        out.radio_friendly_siren = false;
        out.siren_volume_pct = 55;
        out.ui_opacity_pct = 75;
        out.menu_key = VK_F7;
        out.strobe_key = 'K';
        out.yield_toggle_key = 'Y';
        out.pad_menu_mod = 2;
        out.pad_menu_btn = 5;
        out.duck_siren_for_music = true;
        out.synth_music_volume = 0.08f;
        out.bar_offset_z = 0.84f;
        out.bar_yaw_deg = 90;
        out.ignore_cops_in_siren_car = false;
        sm::saveConfig(out, tmpIni);

        sm::Config in;
        sm::loadConfig(in, tmpIni);
        CHECK(in.strobe_color == 2, "INI round-trip strobe_color");
        CHECK(in.strobe_pattern == 3, "INI round-trip strobe_pattern");
        CHECK(nearf(in.side_shift_m, 3.25f), "INI round-trip side_shift_m");
        CHECK(in.cross_stop == true, "INI round-trip cross_stop");
        CHECK(in.yield_enabled == false, "INI round-trip yield_enabled");
        CHECK(in.keep_radio_accessible == false, "INI round-trip keep_radio_accessible");
        CHECK(in.radio_friendly_siren == false, "INI round-trip radio_friendly_siren");
        CHECK(in.siren_volume_pct == 55, "INI round-trip siren_volume_pct");
        CHECK(in.ui_opacity_pct == 75, "INI round-trip ui_opacity_pct");
        CHECK(in.menu_key == VK_F7, "INI round-trip menu_key");
        CHECK(in.strobe_key == 'K', "INI round-trip strobe_key");
        CHECK(in.yield_toggle_key == 'Y', "INI round-trip yield_toggle_key");
        CHECK(in.pad_menu_mod == 2, "INI round-trip pad_menu_mod");
        CHECK(in.pad_menu_btn == 5, "INI round-trip pad_menu_btn");
        CHECK(in.duck_siren_for_music == true, "INI round-trip duck_siren_for_music");
        CHECK(nearf(in.synth_music_volume, 0.08f), "INI round-trip synth_music_volume");
        CHECK(nearf(in.bar_offset_z, 0.84f), "INI round-trip bar_offset_z");
        CHECK(in.bar_yaw_deg == 90, "INI round-trip bar_yaw_deg");
        CHECK(in.ignore_cops_in_siren_car == false, "INI round-trip ignore_cops_in_siren_car");
        DeleteFileA(tmpIni.c_str());
    }

    // 4. SirenYield geometry classification
    {
        sm::Config cfg;
        cfg.oncoming = true;
        cfg.cross_stop = true;

        // Player at (0,0) heading North (0, 1), rangeAhead = 40 m
        auto k1 = sm::yield::classifyTraffic(0, 0, 0, 1, 1, 20, 0, 1, 40, cfg);
        CHECK(k1 == sm::yield::TrafficKind::SameDir, "classifyTraffic: same direction ahead");

        auto k2 = sm::yield::classifyTraffic(0, 0, 0, 1, -2, 25, 0, -1, 40, cfg);
        CHECK(k2 == sm::yield::TrafficKind::Oncoming, "classifyTraffic: oncoming ahead");

        // Crossing from the right heading West toward player's path
        auto k3 = sm::yield::classifyTraffic(0, 0, 0, 1, 18, 22, -1, 0, 40, cfg);
        CHECK(k3 == sm::yield::TrafficKind::Cross, "classifyTraffic: crossing from right toward path");

        // Crossing from the right heading East (away from player's path) -> None
        auto k4 = sm::yield::classifyTraffic(0, 0, 0, 1, 18, 22, 1, 0, 40, cfg);
        CHECK(k4 == sm::yield::TrafficKind::None, "classifyTraffic: crossing away ignored");

        // Too far ahead -> None
        auto k5 = sm::yield::classifyTraffic(0, 0, 0, 1, 0, 55, 0, 1, 40, cfg);
        CHECK(k5 == sm::yield::TrafficKind::None, "classifyTraffic: beyond range ignored");

        // Far behind -> None
        auto k6 = sm::yield::classifyTraffic(0, 0, 0, 1, 0, -20, 0, 1, 40, cfg);
        CHECK(k6 == sm::yield::TrafficKind::None, "classifyTraffic: behind ignored");

        // Cross disabled -> None
        cfg.cross_stop = false;
        auto k7 = sm::yield::classifyTraffic(0, 0, 0, 1, 18, 22, -1, 0, 40, cfg);
        CHECK(k7 == sm::yield::TrafficKind::None, "classifyTraffic: cross_stop=false disables cross");

        // Yield target math (heading North, shift right by 2.5m, speed 10 m/s -> lookAhead 16m)
        float tx = 0, ty = 0;
        sm::yield::computeYieldTarget(0, 20, 0, 1, 10.0f, 1, cfg, &tx, &ty);
        CHECK(nearf(tx, 2.5f) && nearf(ty, 36.0f), "computeYieldTarget: North car shifts East (+2.5, +16)");

        // Passed check
        CHECK(sm::yield::hasPlayerPassed(0, 30, 0, 1, 0, 20, 8.0f), "hasPlayerPassed: true when 10m behind (>8m)");
        CHECK(!sm::yield::hasPlayerPassed(0, 25, 0, 1, 0, 20, 8.0f), "hasPlayerPassed: false when 5m behind (<8m)");
    }

    // 5. Audio synthesizer bounds, zero NaN, smooth output across all 3 tones
    {
        bool allBounded = true;
        bool nonZero = false;
        for (int tone = 0; tone < static_cast<int>(sm::SynthTone::Count); ++tone) {
            double phase = 0.0, lfo = 0.0;
            float maxAbs = 0.0f;
            for (int i = 0; i < 22050; ++i) {
                float s = sm::audio::nextSample(phase, lfo, tone, 22050.0);
                if (!(s == s) || s < -1.001f || s > 1.001f) {
                    allBounded = false;
                    break;
                }
                if (std::fabs(s) > maxAbs) maxAbs = std::fabs(s);
            }
            if (maxAbs > 0.5f) nonZero = true;
        }
        CHECK(allBounded, "synth audio samples finite and bounded in [-1, 1] for all tones");
        CHECK(nonZero, "synth audio produces full-scale non-silent waveform");
    }

    // 6. DualSense / DualShock 4 HID report parsing
    {
        // DualSense USB report (id=0x01, reportSize=64): Cross (0x20) + D-pad Down (0x04) + R1 (0x02) + stick Up
        uint8_t dsUsb[64] = {};
        dsUsb[0] = 0x01;
        dsUsb[1] = 128;  // LX neutral
        dsUsb[2] = 0;    // LY full up -> positive thumbLY
        dsUsb[8] = 0x04 | 0x20; // D-pad Down + Cross
        dsUsb[9] = 0x02;        // R1
        sm::VhPad pad{};
        CHECK(sm::hidpad::parseSonyReport(sm::hidpad::PadKind::DualSense, 64, dsUsb, sizeof(dsUsb), &pad),
              "parse DualSense USB report");
        CHECK((pad.buttons & sm::kPadDpadDown) && (pad.buttons & sm::kPadA) && (pad.buttons & sm::kPadRB),
              "DualSense USB buttons (Down + Cross/A + R1/RB)");
        CHECK(pad.thumbLY > 20000, "DualSense USB stick Y inverted to XInput positive-up");

        // DualSense Bluetooth report (id=0x31): Circle (0x40) + L1 (0x01) + D-pad Left (0x06)
        uint8_t dsBt[78] = {};
        dsBt[0] = 0x31;
        dsBt[9] = 0x06 | 0x40; // D-pad Left + Circle
        dsBt[10] = 0x01;       // L1
        CHECK(sm::hidpad::parseSonyReport(sm::hidpad::PadKind::DualSense, 78, dsBt, sizeof(dsBt), &pad),
              "parse DualSense BT report");
        CHECK((pad.buttons & sm::kPadDpadLeft) && (pad.buttons & sm::kPadB) && (pad.buttons & sm::kPadLB),
              "DualSense BT buttons (Left + Circle/B + L1/LB)");

        // DualShock 4 USB report (id=0x01, reportSize=64): D-pad Up (0x00) + Cross (0x20)
        uint8_t ds4Usb[64] = {};
        ds4Usb[0] = 0x01;
        ds4Usb[5] = 0x00 | 0x20;
        CHECK(sm::hidpad::parseSonyReport(sm::hidpad::PadKind::DualShock4, 64, ds4Usb, sizeof(ds4Usb), &pad),
              "parse DualShock 4 USB report");
        CHECK((pad.buttons & sm::kPadDpadUp) && (pad.buttons & sm::kPadA),
              "DualShock 4 USB buttons (Up + Cross/A)");
    }

    // 7. Menu input blocker key list
    {
        CHECK(sm::input_block::isBlockedKey(VK_UP) && sm::input_block::isBlockedKey(VK_DOWN) &&
              sm::input_block::isBlockedKey(VK_LEFT) && sm::input_block::isBlockedKey(VK_RIGHT) &&
              sm::input_block::isBlockedKey(VK_RETURN) && sm::input_block::isBlockedKey(VK_BACK),
              "input_block blocks arrow keys, Enter, and Backspace while menu open");
        CHECK(!sm::input_block::isBlockedKey('W') && !sm::input_block::isBlockedKey('S') &&
              !sm::input_block::isBlockedKey('H'),
              "input_block leaves driving/horn keys (W/S/H) unblocked");
        sm::input_block::setMenuKeyVk(VK_F11);
        CHECK(sm::input_block::isBlockedKey(VK_F11), "input_block dynamically blocks custom menu key");
        sm::input_block::setMenuKeyVk(VK_F8);
        CHECK(sm::vkKeyName(VK_F8) == "F8" && sm::vkKeyName('J') == "J" && sm::vkKeyName(VK_HOME) == "Home",
              "vkKeyName formats F-keys, letters, and Home");
        CHECK(std::strcmp(sm::padModName(2), "L1 + R1") == 0 && std::strcmp(sm::padBtnName(0), "D-pad Down") == 0,
              "padModName/padBtnName match expected labels");
    }

    if (g_failures == 0) {
        std::printf("\nALL SELF-TESTS PASSED!\n");
        return 0;
    }
    std::fprintf(stderr, "\n%d TEST(S) FAILED!\n", g_failures);
    return 1;
}
