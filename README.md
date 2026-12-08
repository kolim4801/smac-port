# smac-port

A clean-room native engine for **Sid Meier's Alpha Centauri** and its **Alien
Crossfire** expansion, targeting **Linux (x86_64/ARM64), Windows x64 (`mingw-w64`),
and macOS arm64 (`sdl2-compat`)**. Pure C11 and SDL2, with CMake/Ninja. Minimum
Linux hardware target: **Khadas VIM1S**, using GLES2 or software rendering.

**Status (2026-12-08 — v0.2.0).** All 10 core C11 modules (`core`, `platform`,
`render`, `input`, `vfs`, `fmt`, `rules`, `sim`, `ui`, `audio`) plus the companion
`smac_net` static library (`pbem`, `net_mp`, `net_client`, `net_host`) are implemented.
Verification covers Linux x86_64 Release & ASan (`56/56` CTest PASS, `--replay 60`
`bd2acc471cbbc983`), Linux ARM64 cross-build with `qemu-aarch64` (`--replay 60` and
`components`, `smart_ai`, `pbem`, `net_mp`, `vfs`, `qol_mods`), Windows x64 `x86_64-w64-mingw32-gcc`
clean cross-build (`SDL2.dll` + Windows system DLLs only), macOS arm64 AppleClang
(`49/49` portable CTest PASS + `--replay 60`), and MSI Claw `1920x1200@120Hz` Wayland/GLES2
handheld testing.

**Scope qualification:** local hotseat (up to 6 humans mixed with AI), lossless
plaintext legacy v86 `.sav`/`.SC` interchange, passworded `.smacpbem` PBEM turns
(`--pbem-export`/`--pbem-import`/`--pbem-pass`), and peer-hosted LAN TCP `7744` /
UDP `7745` discovery/relay (`--host`/`--join`) with turn-sync hash verification.
**No central matchmaker server, no split-screen, no 7th human.** Any parity claim
must carry this qualification; unqualified “full parity” is not claimed.

**Hardware acceptance:** `L4-14` and `L5-07` physical VIM1S workload and sustained
thermal/memory telemetry remain **Pending physical VIM1S power-on** (`vim1s`
`[OFFLINE]`). Earlier `L0-6` VIM1S KMSDRM/replay bring-up, ARM64 `qemu-aarch64`
verification and MSI Claw Wayland/GLES2 checks are complete; they do not close
the pending physical-board gates. See [VIM1S evidence](docs/VIM1S.md).

## v0.2.0 Enhancements (Opt-In, Classic 1999 Defaults = 0)

- **Map & UI QoL:** PRACX-style tile yield overlay (`Y`), bordered colony preview
  (`Alt+B`), extended zoom (`0.5x..4x`), camera smoothing, CRT/LCD display shaders
  (`Shift+F11`), UI scaling (`100%..150%`), 5-slot rolling AutoSave, `F12` PPM
  screenshot capture, quick-orders radial (`Q`), and controller cheat-sheet.
- **Mod Loader & 48-Faction Setup:** 16-layer read-only `Mods/` VFS overlays (`--overlay`,
  in-game Mod Manager) and mix-and-match 48-faction roster loader.
- **Smart AI & Bugfix Guards:** opt-in `--smart-ai` (`PlusAI`) and `--bugfix-rules`
  (Scient-style rule fixes) stored in `SMACSIM` v11 (`v4..v10` backward-compatible).
- **PBEM & LAN Multiplayer:** `.smacpbem` passworded saves and peer-hosted LAN relay.

## Build and test

```sh
# Linux / macOS (on macOS set PKG_CONFIG_PATH to Homebrew sdl2-compat)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build && ctest --test-dir build --output-on-failure

# Windows x64 cross-compile (from Linux with mingw-w64 + extracted SDL2 dev root)
cmake -S . -B build-win64 -G Ninja -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
  -DSMAC_BUILD_TESTS=OFF -DSMAC_SDL2_INCLUDE_DIR=<SDL2>/include -DSMAC_SDL2_LIBRARY=<SDL2>/lib/libSDL2.dll.a
cmake --build build-win64
```

## Scope

Both games' rules, content, AI behavior, editors, original customization and media
are required. The owner's verified GOG build and the master feature inventory
define the reference. GOG's Planetary Pack includes both games.
[GOG edition](https://www.gog.com/en/game/sid_meiers_alpha_centauri),
[survey and evidence limits](docs/formats/research-notes.md).

Owner-approved additions cover full touch play, controller access across every
screen, hotseat up to 6 humans, opt-in QoL/mod VFS overlays/PlusAI/Scient guards,
and peer-hosted LAN / passworded PBEM (still up to 6 humans, no central server or
split-screen). Mouse and keyboard remain the reference.

## Documentation

| Document | Purpose |
|---|---|
| [AGENTS.md](AGENTS.md) | Binding repository rules |
| [LEGAL.md](LEGAL.md) | Independence, clean-room and distribution policy |
| [Research notes](docs/formats/research-notes.md) | Sourced game/ecosystem/format survey and licence observations |
| [Master plan](docs/plan/MASTER-PLAN.md) | Feature inventory, workstreams, VIM1S gates and OPEN/OWN register |
| [Architecture](ARCHITECTURE.md) | Modules, data flow, determinism and persistence |
| [Roadmap](ROADMAP.md) | L0–L5 gates and canonical tracked slice list |
| [Backlog](BACKLOG.md) | Tagged required follow-up work |
| [Decisions](DECISIONS.md) | Binding requirements and design baselines |

## Game data and development

You need your own lawful copy of the game and expansion. No original code, assets, game strings, rules tables, fonts, audio or movies are distributed here. Intake verifies SHA-256 manifests and reads a private user-data copy without modifying the source installation. Original rules/faction text is interpreted at runtime.

Public host tests use synthetic assets; owner-corpus checks are opt-in and private. First-hand format RE uses the verified owner copy. Physical VIM1S and device tests use OWN-2/OWN-3. New implementation and helpers must be C11; no Python or C++ core. Use `build/` or `/srv/storage/tmp` and `TMPDIR=/srv/storage/tmp`, never `/tmp`. One agent writes this repository at a time.

Family projects: `swat3-port`, `isleforge`, `realmrun`. Their notes-first RE and resource-budget conventions inform this plan; their game-specific features do not extend this project's scope.

## Licences and independence

New code: [GPL-3.0-or-later](LICENSE). New documentation: [CC BY 4.0](LICENSE-docs). Those licences do not cover the proprietary game or cited third-party works. This independent interoperability project is not affiliated with or endorsed by Firaxis Games, Electronic Arts, 2K or GOG. See [LEGAL.md](LEGAL.md).
