# SirenMod.asi v1.3.0 — Roof Customisation Sirens & Integrated SirenYield

A native x64 `.asi` mod for **GTA VI Xbox Series `1.0.2.1`** running on **VODKA** (`ViceHook 0.3.2` / newer `ViceHook` / `VISE`).

Install real native emergency sirens, physical roof lightbars/beacons, and optional 3D strobe lights on **any vehicle** (including sports cars, SUVs, trucks, vans, and motorbikes) from a Customs mod-shop **Roof Sirens** menu — with **Make Way (`siren-yield`)** integrated directly in C++20.

## Special Thanks & Credits

A huge thank you to **[@nilszh](https://github.com/nilszh)** for creating the original **[Make Way (`siren-yield`)](https://github.com/nilszh/make-way)** script!
The integrated `SirenYield` traffic-yielding engine in this mod (`siren_yield.h` / `siren_yield.cpp`) is a native C++20 port of `nilszh/make-way` (MIT License, Copyright (c) 2026 nilszh), including the traffic classification logic, persistent side selection, mission-entity protection, and crash-guard design.

Additional thanks to the open-source GTA VI modding community whose docs and SDKs made this possible:
- [ViceHook](https://github.com/0x000NULL/vicehook) — `.asi` script hook & native ABI
- [VISE](https://github.com/letilav0/VISE) — verified `1.0.2.1` native hashes & RE documentation
- [Kerosene](https://github.com/ACDevkit/Kerosene) — vehicle mod component & siren part research

## Features

1. **Mod Shop — Roof Sirens (`F8` / `RB + D-pad Down`)**
   - Works on **any vehicle with a mod component** (sports cars, supercars, muscle cars, sedans, SUVs, trucks, vans, and motorbikes).
   - Auto-prompts at **Customs / Vehicle Mod Shops only** (NOT Pay 'n' Spray, paint/vinyl, or body/repair shops):
     - **Lowballers Customs** (Balsero, Vice City)
     - **Rideout Customs** (Crosstown, Vice City)
     - **Stockyard Speedshop** (Stockyard, Vice City)
     - **Euroform Automotive** (Little Cuba, Vice City)
     - **Capri Classic** (Capri)
     - **One-Eyed Willie's Customs** (North Leonard County)
     - **Two Wheel Fury Motorsports** (Southside, Vice City)
   - For other Customs shops (such as **Vice Auto Customs**, **Coastal Auto Care**, **Wasteland Off-Road**, **Dirt Merchants**, **Ledford Motorcycle Workshop**, or **Whisler Motorsport**), stand there and click **Save Current Spot as Customs** in the **Yield / Shops** tab to save it to `[ExtraShops]` in `mods\SirenMod.ini`.
   - Toggle **Customs Shops Only Install** (`ON`/`OFF`) in **Yield / Shops** (or `CustomsOnlyInstall=1` in `mods\SirenMod.ini`) to restrict installation strictly to Customs mod shops.
   - **Install Native Siren (Horn Toggle)**: fits the 4 verified core GTA VI `1.0.2.1` emergency siren parts (`0x4FD248B1`, `0xE98F6CA0`, `0xECEABCD5`, `0x8B99F1D5`) via `addPart` (bypasses kit checks; catalog lookup first with memory-scan fallback). Press the **horn** to toggle the real native siren.
   - **Physical Roof Lightbars & Beacons**: dynamically discovers available `cmn_siren_roofbar*` / `cmn_siren_roof_round_*` parts from `g_ModItemCatalog` (finds 5 bars `cmn_siren_roofbar1_01`–`05` on `1.0.2.1`) and fits them plus the 4 native siren parts.
   - **3D Dynamic Roof Strobe Lights (Any Vehicle)**: optional `DRAW_LIGHT_WITH_RANGE` flashing roof lights (4 color themes, 4 patterns: `Alternating`, `Double-Flash`, `Wig-Wag`, `Sweep`, adjustable height offset) plus optional headlight wig-wag & alternating indicators.
   - **Auto Synth Audio Fallback**: lightweight WinMM siren synth (`Wail` / `Yelp` / `Phaser`) that only plays when manual strobe mode is ON and the vehicle does not already have native siren audio playing.
   - **Persistent Crash Guards**: saves per-native `[Guard]` states in `mods\SirenMod.ini` for light and traffic natives (and intentionally omits `GET_MODEL_DIMENSIONS` `0x2FAB58182347222A`, which faulted with `0xC0000005` under ViceHook `0.3.2` on `1.0.2.1`).

2. **Integrated SirenYield (ported from [nilszh/make-way](https://github.com/nilszh/make-way))**
   - Works for both native sirens (`IS_VEHICLE_SIREN_ON`) and manual SirenMod strobe mode.
   - Same-direction traffic pulls aside and keeps its assigned side for 15 s.
   - Oncoming traffic slows down and keeps right.
   - Optional cross-traffic braking at junctions (off by default; toggle in **Yield / Shops**).
   - Mission-entity protection leaves story mission vehicles and drivers untouched.
   - Compact HUD line while active (`Siren: X near, Y making way, Z stopped`), hidden while the `F8` menu is open.
   - Automatically pauses when browsing the menu or parked inside a Customs shop.

## Controls

| Action | Keyboard | Controller |
| --- | --- | --- |
| Open / close Roof Sirens menu | `F8` | `RB + D-pad Down` |
| Navigate / adjust / apply | `Up/Down` (`W/S`), `Left/Right` (`A/D`), `Enter` (`E`), `Esc` / `Backspace` | D-pad, `A`, `B` |
| Switch tab (`Roof Sirens` / `Yield / Shops`) | `Q` or `Tab` | `LB` / `RB` |
| Toggle SirenYield (Make Way) on/off | `Ctrl + J` | — |
| Quick-toggle Roof Strobe on current vehicle | `Shift + J` | — |
| Toggle native siren (once installed) | Horn | Horn |

## Installation

Download **`SirenMod-v1.3.0.zip`** from **[Releases](https://github.com/Doffo-1/SirenMod/releases/latest)** (or `dist\SirenMod-v1.3.0.zip`) and extract it **directly into your VODKA `mods\` folder** (so `SirenMod.asi` sits at `vodka-win64\mods\SirenMod.asi`).
1. Remove or disable any standalone `scripts\siren-yield.luau` if you had Make Way installed separately, so SirenYield doesn't run twice.
2. Launch the game and check `mods\ViceHook.log` for `[SirenMod] loaded v1.3.0 ...`.
3. Settings and crash-guard states are auto-saved to `mods\SirenMod.ini`.

## Build & Self-Test

Requires Visual Studio 2022 Build Tools (x64 C++). Zero external dependencies (static CRT; only imports `KERNEL32.dll`, `USER32.dll`, `WINMM.dll`).

```bat
build.bat
build\self_test.exe
```

## License

MIT License — see [LICENSE](LICENSE). The integrated SirenYield port preserves the original MIT copyright notice for **[nilszh/make-way](https://github.com/nilszh/make-way)**.
