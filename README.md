# SirenMod.asi v2.0.0 — Roof Customisation Sirens & Integrated SirenYield

A native x64 `.asi` mod for **GTA VI Xbox Series `1.0.2.1`** running on **VODKA** (`ViceHook 0.3.2` / newer `ViceHook` / `VISE`).

Install real native emergency sirens, 3D flashing roof strobes (with **working car radio!**), and integrated **Make Way (`siren-yield`)** traffic yielding on **any vehicle** (sports cars, supercars, muscle cars, sedans, SUVs, trucks, vans, and motorbikes) from a translucent, VODKA 0.8.1-style **`Simple` / `Advanced`** popup menu with customizable keybinds and controller support.

## Special Thanks & Credits

A huge thank you to **[@nilszh](https://github.com/nilszh)** for creating the original **[Make Way (`siren-yield`)](https://github.com/nilszh/make-way)** script!
The integrated `SirenYield` traffic-yielding engine in this mod (`siren_yield.h` / `siren_yield.cpp`) is a native C++20 port of `nilszh/make-way` (MIT License, Copyright (c) 2026 nilszh), including the traffic classification logic, persistent side selection, mission-entity protection, and crash-guard design.

Additional thanks to the open-source GTA VI modding community whose docs and SDKs made this possible:
- [ViceHook](https://github.com/0x000NULL/vicehook) — `.asi` script hook & native ABI
- [VISE](https://github.com/letilav0/VISE) — verified `1.0.2.1` native hashes & RE documentation
- [Kerosene](https://github.com/ACDevkit/Kerosene) — vehicle mod component & siren part research

## What's New in v2.0.0

- **Customizable Opening Button & Keybinds** (**Advanced** tab, persisted to `[Controls]` in `mods\SirenMod.ini`):
  - **Menu Open Key** (default `F8`): press `Enter` and tap any key (`Esc` cancels; `Insert` and `` ` `` are protected for ViceHook). Dynamically updates `input_block`.
  - **Yield Toggle Key (`Ctrl+`)** (default `J`) & **Strobe Toggle Key (`Shift+`)** (default `J`): live press-a-key rebinding.
  - **Controller Open Modifier** (`R1 / RB`, `L1 / LB`, `L1 + R1`, `None`) & **Controller Open Button** (`D-pad Down/Up/Left/Right`, `Tri / Y`, `Sq / X`, `Opt / Start`, `Share / Back`).
- **VODKA 0.8.1-Style Translucent Rounded UI**: smooth rounded corners, adjustable transparency (`UI Opacity` `40%–100%`, default `82%`), frosted dark slate cards, top-right status badge pill (`READY` / `SIREN ON` / `PARTIAL` / `MUTED`), segmented **`Simple` | `Advanced`** pill tabs, and color-coded value pills — running on a dedicated UI thread so Frame Generation stays stable.
- **`Simple` & `Advanced` Tabs**:
  - **`Simple`**: `Siren` (`OFF - Install` / `ON (Remove)`), `Siren Volume` (`0% (Muted)`–`100%`), `Radio-Friendly (Keep Music)`, `Roof Strobe Lights`, `Strobe Color`, `Make Way (SirenYield)`, `Cops Ignore This Car`, `UI Opacity`, and `Reset Settings to Default`.
  - **`Advanced`**: `Unmarked Siren (No Bar)`, `Police Slot:` lightbars (labeled `Police Only`), `Remove Siren & Roof Lightbar`, roof light X/Y/Z & glow offsets, strobe pattern/wig-wag/glow, synth fallback/tone/music ducking, radio controls, all SirenYield tuning, `Menu Renderer`, custom keybinds, Customs shop controls, and `Debug Log`.
- **Working Car Radio WITH the Real Cop Cruiser Siren (`RadioFriendlySiren=1`, default ON)**: isolated that core siren part 1 (`0x4FD248B1`, slot `0x6E24E5B7`) is what disables the car radio! Installing now fits only **parts 2–4** (`0xE98F6CA0`, `0xECEABCD5`, `0x8B99F1D5`) and removes part 1 if present — keeping the real cop cruiser siren **and** SirenYield working alongside full radio playback.
- **Toggle-to-Remove & Shared-Slot `0x3B15E7E2` Fix**: selecting an already-installed siren option removes it cleanly; legacy removal only touches installed lightbars (never strips hood part `0x17BE2B92`).

## Important Notes

- **Physical lightbars (`Police Slot: ...`) only fit police vehicles**: non-police cars (like sports cars) lack a roof-lightbar bone, so the mesh clips into the door/origin. Use **Simple → Siren** (3D roof strobes + real cop siren) for non-police cars.
- **Siren Volume**: GTA VI has no verified per-vehicle native siren volume scalar — `0%` mutes the native siren (`SET_VEHICLE_HAS_MUTED_SIRENS`), while `1%–100%` plays the native siren and scales synth/ducked audio.
- **Siren Removal**: GTA VI may keep the horn/radio state cached on a spawned car instance after all siren parts are removed; respawn the car if needed.
- **`Cops Ignore This Car`**: calls `SET_POLICE_IGNORE_PLAYER(ped, true)` while inside a siren-modded vehicle (blocks wanted aggro until you exit, remove the siren, or turn it off).

## Default Controls (All Customizable in `Advanced`)

| Action | Keyboard | Controller |
| --- | --- | --- |
| Open / close menu | `F8` | `R1 / RB + D-pad Down` |
| Navigate / adjust / apply | Arrows, `Enter`, `Esc` / `Backspace` | D-pad / Left Stick, `Cross / A`, `Circle / B` |
| Switch tab (`Simple` / `Advanced`) | `PgUp` / `PgDn`, `Q`, or `Tab` | `L1 / R1` or `LB / RB` |
| Toggle SirenYield (Make Way) | `Ctrl + J` | — |
| Quick-toggle Roof Strobe | `Shift + J` | — |
| Toggle native siren (once installed) | Horn | Horn |

## Installation

Download **`SirenMod-v2.0.0.zip`** from **[Releases](https://github.com/Doffo-1/SirenMod/releases/latest)** (or `dist\SirenMod-v2.0.0.zip`) and extract it **directly into your VODKA `mods\` folder** (so `SirenMod.asi` sits at `vodka-win64\mods\SirenMod.asi`).
1. Remove or disable any standalone `scripts\siren-yield.luau` if you had Make Way installed separately, so SirenYield doesn't run twice.
2. Launch the game and check `mods\ViceHook.log` for `[SirenMod] loaded v2.0.0 ...`.
3. Settings, keybinds, and crash-guard states are auto-saved to `mods\SirenMod.ini`.

## Build & Self-Test

Requires Visual Studio 2022 Build Tools (x64 C++). Zero external runtime dependencies (static CRT; imports only `KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `HID.dll`, `SETUPAPI.dll`).

```bat
build.bat
build\self_test.exe
```

## License

MIT License — see [LICENSE](LICENSE). The integrated SirenYield port preserves the original MIT copyright notice for **[nilszh/make-way](https://github.com/nilszh/make-way)**.
