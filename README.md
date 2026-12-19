# SirenMod.asi v1.3.4 — Roof Customisation Sirens & Integrated SirenYield

A native x64 `.asi` mod for **GTA VI Xbox Series `1.0.2.1`** running on **VODKA** (`ViceHook 0.3.2` / newer `ViceHook` / `VISE`).

Install real native emergency sirens, 3D flashing roof strobes (plus optional police-slot lightbars), and integrated **Make Way (`siren-yield`)** traffic yielding on **any vehicle** (including sports cars, SUVs, trucks, vans, and motorbikes) from a compact FrameGen-safe Customs mod-shop menu.

## Special Thanks & Credits

A huge thank you to **[@nilszh](https://github.com/nilszh)** for creating the original **[Make Way (`siren-yield`)](https://github.com/nilszh/make-way)** script!
The integrated `SirenYield` traffic-yielding engine in this mod (`siren_yield.h` / `siren_yield.cpp`) is a native C++20 port of `nilszh/make-way` (MIT License, Copyright (c) 2026 nilszh), including the traffic classification logic, persistent side selection, mission-entity protection, and crash-guard design.

Additional thanks to the open-source GTA VI modding community whose docs and SDKs made this possible:
- [ViceHook](https://github.com/0x000NULL/vicehook) — `.asi` script hook & native ABI
- [VISE](https://github.com/letilav0/VISE) — verified `1.0.2.1` native hashes & RE documentation
- [Kerosene](https://github.com/ACDevkit/Kerosene) — vehicle mod component & siren part research

## What's New in v1.3.4

- **Fixed shared slot `0x3B15E7E2` removal bug**: v1.3.3 called `removeModItemAndSlot` on uninstalled `cmn_siren_roofbar*` items, which resolved shared slot `0x3B15E7E2`, stripping hood/body part `0x17BE2B92` and one of the 4 siren parts on every install. v1.3.4 now inspects the vehicle's live mod parts first and only removes legacy lightbar hashes that are actually installed.
- **`Reset All Settings to Default` button** in **Yield / Shops**: resets all settings to clean defaults (`SynthFallback=0`, `DuckSirenForMusic=0`, `SynthTone=0` Wail, `ShowHud=0`, `UseNativePopup=1`, default strobe/roof offsets), unmutes the native cruiser siren, stops synth audio, and saves `mods\SirenMod.ini`.

## What's New in v1.3.3

- **Explicit non-police lightbar note**: added a visible `Note: Lightbars won't fit non-police cars` row inside the **Roof Sirens** tab plus a warning toast when fitting a `Police Slot:` lightbar. *(Physical `cmn_siren_roofbar*` mod-slot lightbars require a police vehicle's roof-lightbar bone; non-police cars clip them into the door/origin. Use **Install Siren + 3D Roof Strobes** for normal cars and sports cars.)*
- **Stronger legacy siren & lightbar removal (`Remove Siren & Roof Lightbar`)**: now removes the 4 siren parts, the 4 hardcoded verified `1.0.2.1` siren slot hashes (`0x6E24E5B7`, `0x6BB95519`, `0x2964C66A`, `0xA239AC32`), dynamically resolved `GET_VEHICLE_MOD_ITEM_SLOT` hashes for all 21 known `cmn_siren_roofbar*` / `round_*` items, and scans the vehicle's live mod parts list to strip sirens/bars installed by older versions or previous sessions.
- **Radio retry & diagnostics**: logs `radio(...): before -> after` states in `mods\ViceHook.log` and retries `TURN_PLAYER_RADIO_ON` / `TURN_ENTITY_RADIO_ON` / `SET_ENTITY_RADIO_VOLUME` 0.5 s after install or siren activation. *(Note: GTA VI may still hard-mute vehicle radios while the 4 native police siren parts are installed.)*
- **Safe tab-switch keys**: added `PageUp` / `PageDown` alongside `Q` / `Tab` and `L1` / `R1` so keyboard users can switch tabs without opening GTA VI's `Tab` vehicle-controls wheel (`HEADLIGHTS / LOW BEAM`).

## What's New in v1.3.2

- **Dedicated UI thread for `Compact Popup` menu**: moved all Win32 `HWND` creation, painting, and message pumping off GTA VI's script fiber onto a dedicated background UI thread using `SirenMod.asi`'s own `HMODULE` and guarded window/paint checks.
- **Live `Menu Renderer` toggle** in **Yield / Shops**: switch between `Compact Popup` (`UseNativePopup=1`) and `In-Game Overlay` (`UseNativePopup=0`) without editing the INI.
- **Diagnostic menu breadcrumbs**: logs menu open/close and renderer switches in `mods\ViceHook.log`.

## What's New in v1.3.1

- **FrameGen-Safe Compact Popup Menu (`[UI] UseNativePopup=1`, default ON)**: renders the `F8` menu in a compact non-activating Win32 GDI popup window (`460px` wide) instead of triggering ViceHook `0.3.2`'s fullscreen `1920x1080` layered overlay, which caused black screens with DLSS Frame Generation / MFG-Unlocker. Set `UseNativePopup=0` in `mods\SirenMod.ini` to fall back to ViceHook's overlay. *(Note: other plugins that draw through ViceHook `0.3.2`'s overlay, such as Kerosene's menu, may still flicker while FrameGen is enabled.)*
- **Instant `Install Siren + 3D Roof Strobes`**: removed the blocking 300-frame `spawnObject("cmn_siren_roofbar1_01")` prop spawn attempt (which hung ~15 s and failed because `cmn_siren_roofbar1_01` is a vehicle mod fragment, not a standalone world prop). Installing now finishes immediately with native siren parts + 3D flashing roof strobes + 2.8 s preview flash + hood/body snapshot restore.
- **Clear `Police Only` slot labeling**: catalog-discovered `cmn_siren_roofbar*` items remain under `Police Slot: ...` (marked `Police Only`, because non-police sports cars mount them sideways inside the door).

## Features

1. **Mod Shop — Roof Sirens (`F8` or DualSense `R1 + D-pad Down` / Xbox `RB + D-pad Down`)**
   - Works on **any vehicle with a mod component** (sports cars, supercars, muscle cars, sedans, SUVs, trucks, vans, and motorbikes).
   - Auto-prompts at **Customs / Vehicle Mod Shops only** (NOT Pay 'n' Spray, paint/vinyl, or body/repair shops):
     - **Lowballers Customs** (Balsero, Vice City)
     - **Rideout Customs** (Crosstown, Vice City)
     - **Stockyard Speedshop** (Stockyard, Vice City)
     - **Euroform Automotive** (Little Cuba, Vice City)
     - **Capri Classic** (Capri)
     - **One-Eyed Willie's Customs** (North Leonard County)
     - **Two Wheel Fury Motorsports** (Southside, Vice City)
   - For other Customs shops (such as **Vice Auto Customs**, **Coastal Auto Care**, **Wasteland Off-Road**, **Dirt Merchants**, **Ledford Motorcycle Workshop**, or **Whisler Motorsport**), park there and click **Save Current Spot as Customs** in the **Yield / Shops** tab to persist it in `[ExtraShops]`.
   - Toggle **Customs Shops Only Install** (`ON`/`OFF`) in **Yield / Shops** (or `CustomsOnlyInstall=1` in `mods\SirenMod.ini`).
   - **Install Siren + 3D Roof Strobes**: fits the 4 verified core GTA VI `1.0.2.1` emergency siren parts (`0x4FD248B1`, `0xE98F6CA0`, `0xECEABCD5`, `0x8B99F1D5`) via `addPart` (bypasses kit checks; catalog lookup first with memory-scan fallback), removes any old stuck door bar, snapshots/restores original body parts (e.g. hood/bonnet), and arms 3D flashing roof lights + wig-wag headlights/indicators synced to the horn.
   - **Install Unmarked Siren (No Bar)**: sleeper setup with native siren + armed 3D strobes + 2.5 s preview flash.
   - **Police Slot Lightbars (`Police Slot: ...`)**: optional catalog-discovered `cmn_siren_roofbar*` items labeled `Police Only` for police vehicles with proper roof slots.
   - **3D Dynamic Roof Strobe Lights (Any Vehicle)**: `DRAW_LIGHT_WITH_RANGE` flashing roof lights (4 color themes, 4 patterns: `Alternating`, `Double-Flash`, `Wig-Wag`, `Sweep`), live X/Y/Z roof position sliders, glow height offset, and optional headlight wig-wag & alternating indicators.
   - **Real Cop Siren by Default**: `SynthFallback=0` and `DuckSirenForMusic=0` by default so the real GTA VI police-car siren always plays unless you opt in to the WinMM synth (`Wail` / `Yelp` / `Phaser`) or music ducking.
   - **Radio Accessible**: **Keep Radio On w/ Siren** (default `ON`) restores radio playback if the game shuts it off when activating the siren, plus a one-click **Enable Vehicle Radio Now** button.
   - **Cops Ignore This Siren Car** (default `ON`): marks modded siren vehicles owned/not-stolen/no-wanted-influence and sets `SET_POLICE_IGNORE_PLAYER` while driving them, restoring normal police behavior on exit or removal.
   - **Remove Siren & Roof Lightbar**: clears overrides/mutes, stops active siren state, removes the 4 siren parts plus resolved slot hashes, restores any missing original body panels (e.g. hood/bonnet), and verifies removal 0.5 s later.
   - **Full Controller Support + Arrow Key Isolation**: built-in read-only HID reader for **PlayStation DualSense / Edge (USB & Bluetooth)** and **DualShock 4**, plus XInput/SDL3 and `VK_GAMEPAD_*`. Blocks Arrow keys, Enter, Backspace, Esc, Tab, Q, and F8 from reaching the game while the menu is open (driving/horn keys `W`/`S`/`H` remain untouched).
   - **Persistent Crash Guards**: saves per-native `[Guard]` states in `mods\SirenMod.ini` (and intentionally omits `GET_MODEL_DIMENSIONS` `0x2FAB58182347222A`, which faulted with `0xC0000005` under ViceHook `0.3.2` on `1.0.2.1`).

2. **Integrated SirenYield (ported from [nilszh/make-way](https://github.com/nilszh/make-way))**
   - Works for both native sirens (`IS_VEHICLE_SIREN_ON`) and manual SirenMod strobe mode.
   - Same-direction traffic pulls aside and keeps its assigned side for 15 s.
   - Oncoming traffic slows down and keeps right.
   - Optional cross-traffic braking at junctions (off by default; toggle in **Yield / Shops**).
   - Mission-entity protection leaves story mission vehicles and drivers untouched.
   - **HUD Status Line is OFF by default** (`ShowHud=0`) so no debug text covers the screen while driving; enable it in **Yield / Shops** if wanted.
   - Automatically pauses when browsing the menu or parked inside a Customs shop.

## Controls

| Action | Keyboard | Controller |
| --- | --- | --- |
| Open / close Roof Sirens menu | `F8` | `R1 / RB + D-pad Down` |
| Navigate / adjust / apply | Arrows, `Enter`, `Esc` / `Backspace` | D-pad / Left Stick, `Cross / A`, `Circle / B` |
| Switch tab (`Roof Sirens` / `Yield / Shops`) | `PgUp`/`PgDn`, `Q`, or `Tab` | `L1 / R1` or `LB / RB` |
| Toggle SirenYield (Make Way) on/off | `Ctrl + J` | — |
| Quick-toggle Roof Strobe on current vehicle | `Shift + J` | — |
| Toggle native siren (once installed) | Horn | Horn |

## Installation

Download **`SirenMod-v1.3.4.zip`** from **[Releases](https://github.com/Doffo-1/SirenMod/releases/latest)** (or `dist\SirenMod-v1.3.4.zip`) and extract it **directly into your VODKA `mods\` folder** (so `SirenMod.asi` sits at `vodka-win64\mods\SirenMod.asi`).
1. Remove or disable any standalone `scripts\siren-yield.luau` if you had Make Way installed separately, so SirenYield doesn't run twice.
2. Launch the game and check `mods\ViceHook.log` for `[SirenMod] loaded v1.3.4 ... popup=1`.
3. Settings and crash-guard states are auto-saved to `mods\SirenMod.ini`.

## Build & Self-Test

Requires Visual Studio 2022 Build Tools (x64 C++). Zero external runtime dependencies (static CRT; imports only `KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `HID.dll`, `SETUPAPI.dll`).

```bat
build.bat
build\self_test.exe
```

## License

MIT License — see [LICENSE](LICENSE). The integrated SirenYield port preserves the original MIT copyright notice for **[nilszh/make-way](https://github.com/nilszh/make-way)**.
