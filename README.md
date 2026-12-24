# smac-port

A clean-room native engine for **Sid Meier's Alpha Centauri** and its **Alien
Crossfire** expansion, targeting **Linux (x86_64/ARM64), Windows x64 (`mingw-w64`),
and macOS arm64 (`sdl2-compat`)**. Pure C11 and SDL2, with CMake/Ninja. Minimum
Linux hardware target: **Khadas VIM1S**, using GLES2 or software rendering.

**Status (2026-12-24 — v0.2.5).** All 10 core C11 modules (`core`, `platform`,
`render`, `input`, `vfs`, `fmt`, `rules`, `sim`, `ui`, `audio`) plus the companion
`smac_net` static library (`pbem`, `net_mp`, `net_client`, `net_host`) are implemented.
Verification covers:

- Linux `x86_64`: `57/57` Release CTest PASS (synthetic + `SMAC_TEST_DATA_DIR` owner corpus), ASan/UBSan/LSan 0 leaks / 0 UBSan errors, `gcc -fanalyzer` 0 findings on modified files, `./tools/check-clean.sh` clean, deterministic `--replay 60` digest `bd2acc471cbbc983`.
- Linux `ARM64` / Khadas VIM1S: `aarch64-linux-gnu-gcc` Release NEON cross-build (`0` warnings) + physical VIM1S Panfrost Wayland GLES2 smoke & owner `test_perf_l2` (`frame_p50=5.05-5.07ms`, `frame_p95=8.64-8.66ms`, `voxel_kib=147.7`, `rss_mib=42.3`, recorded prior to final review-gate audio/UI/renderer polishes; `v0.2.2` 10-minute / `607s` sustained run at `43.8 -> 44.1 C` also verified; 60-minute sustained soak `L4-14`/`L5-07` remains **Open**).
- Windows `x64`: `x86_64-w64-mingw32-gcc` `0`-warning Release build (`-DSMAC_BUILD_TESTS=OFF`, `SDL2.dll` + system DLLs only), Wine `--version` `0.2.5` & `--headless --replay 10` `bd2acc471cbbc983` (+ prior `v0.2.2` real GOG SMAC/SMAX & encrypted `.smacpbem` round-trip verification).
- macOS `arm64`: `AppleClang 21.0` Release build (`0` warnings in `src/`, `test_smoothness.c`, `test_components.c`), `50/50` portable CTest PASS, `--replay 60` `bd2acc471cbbc983`.
- MSI Claw `1920x1200@120Hz` Wayland/GLES2 handheld testing (historical).

**Scope qualification:** local hotseat (up to 6 humans mixed with AI), lossless
plaintext legacy v86 `.sav`/`.SC` interchange, passworded `.smacpbem` PBEM turns
(`--pbem-export`/`--pbem-import`/`--pbem-pass`), and peer-hosted LAN TCP `7744` /
UDP `7745` discovery/relay (`--host`/`--join`) with turn-sync hash verification.
**No central matchmaker server, no split-screen, no 7th human.** Any parity claim
must carry this qualification; unqualified “full parity” is not claimed.

**Hardware acceptance:** The `v0.2.5` physical VIM1S owner `test_perf_l2` run recorded `frame_p50=5.05-5.07ms`, `frame_p95=8.64-8.66ms`, `voxel_kib=147.7`, and `rss_mib=42.3` before review-gate polishes. The `v0.2.2` 10-minute / `607s` sustained run recorded `43.8 -> 44.1 C`, peak `44.4 C`, and `94 -> 123 MB` of `1935 MB` RAM. The separate 60-minute sustained thermal/memory soak under `L4-14`/`L5-07` remains **Open**. See [VIM1S evidence](docs/VIM1S.md).

## What's New in v0.2.3–v0.2.5

- **Smoothness Packs v1–v4:** Fast GLES2 uploads and multi-rect dirty uploads; scrollable terrain cache and word-packed hash; single-pass voxels and separate UI voxel cache; cached console surface; zero-copy/single-pass RGBA32 FMV and shader modes 0/1/2 parity; console-only GPU zoom with inverse hit-testing; lock-free speech decode, pinned active-theme ambient audio, 64-bit mixer and 2:1 box anti-aliasing; dynamic display-refresh pacing; gated cursor coalescing, pinch zoom and sub-pixel pan; sliced async AI and move FX.

- **v0.2.2 Fix & Verification:** Win32 VFS mount-point/symlink check fix `vfs_win32_check_dir_handle` (opening each directory handle atomically with `FILE_FLAG_OPEN_REPARSE_POINT` and `GetFileInformationByHandle` to reject Windows symlinks, junctions `0xA0000003`, and in-tree reparse points without TOCTOU or `FindFirstFileA` trailing-slash issues, while permitting Wine mount points) + Wine real GOG SMAC/SMAX & encrypted PBEM round-trip (`--pbem-pass`), C11 `remove()` in `test_pbem`, physical VIM1S owner benchmarks & 10-min sustained run.
- **v0.2.1 Hardening:** Strict-aliasing & fd guards in `net_*`, `BYE` + trailing frame exit, bounded RX/chat caps, `EWOULDBLOCK`/`EINTR` handling, portable VFS `overlay_count` & case-collision fixes, SmartAI alloc/coastal-hull/borehole fixes, 21-tile base colony preview, rolling autosave/`Mods/` sorting & load-order + scroll, Windows save-path support, `gcc -fanalyzer` / `clang --analyze` cleanup, and new regression tests.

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

Public host tests use synthetic assets; owner-corpus checks are opt-in and private. First-hand format RE uses the verified owner copy. Physical VIM1S and device tests use OWN-2/OWN-3. Builds use standard CMake/Ninja (build/). New implementation and helpers must be C11 with SDL2; no Python or C++ core.

Family projects: `swat3-port`, `isleforge`, `realmrun`. Their notes-first RE and resource-budget conventions inform this plan; their game-specific features do not extend this project's scope.

## Licences and independence

New code: [GPL-3.0-or-later](LICENSE). New documentation: [CC BY 4.0](LICENSE-docs). Those licences do not cover the proprietary game or cited third-party works. This independent interoperability project is not affiliated with or endorsed by Firaxis Games, Electronic Arts, 2K or GOG. See [LEGAL.md](LEGAL.md).
