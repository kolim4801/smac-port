# smac-port

A clean-room native engine for **Sid Meier's Alpha Centauri** and its **Alien
Crossfire** expansion, targeting **Linux (x86_64/ARM64), Windows x64 (`mingw-w64`),
and macOS arm64 (`sdl2-compat`)**. Pure C11 and SDL2, with CMake/Ninja. Minimum
Linux hardware target: **Khadas VIM1S**, using GLES2 or software rendering.

**Status (v1.0.0 — Stable).** All 10 core C11 modules (`core`, `platform`,
`render`, `input`, `vfs`, `fmt`, `rules`, `sim`, `ui`, `audio`) plus the companion
`smac_net` static library (`pbem`, `net_mp`, `net_client`, `net_host`, `matchmaker`) are implemented.
Verification for `v0.3.0`:

- Linux `x86_64` Release: `0.3.0`, `58/58` CTest PASS (synthetic + `SMAC_TEST_DATA_DIR` owner corpus), `0` warnings; real owner Chiron `test_perf_l2`: `frame_p50=0.30ms`, `frame_p95=0.74ms`, `frame_p99=3.87ms`, `cmd_p95=0.003ms`, `round_p95=0.12ms`, `rss_mib=61.1`, `voxel_kib=147.7`. ASan/UBSan/LSan: `57/57` synthetic + `3/3` owner (`visual_parity`, `audio`, `immersion`), `0` leaks/errors. `gcc -fanalyzer` clean on new `v0.3.0` units (existing `iso_assets.c` compound-literal / `net_client.c` / `ui_hotseat.c` notes benign); `./tools/check-clean.sh` clean; `--replay 60` digest `bd2acc471cbbc983`.
- Linux `ARM64` / Khadas VIM1S: `aarch64-linux-gnu-gcc` Release NEON (`0` warnings); physical VIM1S `--version` `0.3.0`, `test_components` `33` checks OK, `test_immersion` PASS, `--replay 60` `bd2acc471cbbc983`, live Wayland/Panfrost GLES2 `--render gles2 --ticks 30` OK (`42.9 C`). Synthetic `test_perf_l2`: `frame_p50=5.64ms`, `frame_p95=11.78ms`, `frame_p99=67.98ms` (single cold-frame spike; `p99 <= 50.0` budget tripped on uncached synthetic CPU run), `rss_mib=8.4`, `voxel_kib=21.1`. Prior `v0.2.5` owner Chiron run: `frame_p50=5.05-5.07ms`, `frame_p95=8.64-8.66ms`, `voxel_kib=147.7`, `rss_mib=42.3`, before final review-gate audio/UI/renderer polishes; `v0.2.2` 10-minute / `607s` run at `43.8 -> 44.1 C`; 60-minute soak `L4-14`/`L5-07` was subsequently verified on `v0.3.1`.
- Windows `x64`: `x86_64-w64-mingw32-gcc` `0`-warning Release build (`-DSMAC_BUILD_TESTS=OFF`, `SDL2.dll` + system DLLs only); Wine `--version` `0.3.0` and `--headless --replay 10` `bd2acc471cbbc983` (prior `v0.2.2` real GOG SMAC/SMAX & encrypted `.smacpbem` round-trip verification).
- macOS `arm64`: `AppleClang 21.0` Release build (`0` warnings in `src/` and `test_immersion.c`), `51/51` portable CTest PASS, `--replay 60` `bd2acc471cbbc983`; `--version` `0.3.0` and `test_components` `33` checks OK (re-verified on `mac`).
- MSI Claw `1920x1200@120Hz` Wayland/GLES2 handheld testing (historical).

**Scope qualification:** local hotseat (up to 7 humans mixed with AI), lossless
plaintext and obfuscated multiplayer legacy v86 `.sav`/`.SC` interchange, passworded `.smacpbem` PBEM turns
(`--pbem-export`/`--pbem-import`/`--pbem-pass`), and peer-hosted LAN TCP `7744` /
UDP `7745` discovery/relay (`--host`/`--join`) with turn-sync hash verification.
Optional side-by-side split-screen (`--split-screen` or the Preferences toggle)
provides strict per-faction fog-of-war isolation. An optional self-hosted TCP
matchmaker/lobby server uses `--matchmaker [PORT]` and `--lobby HOST[:PORT]`
(default port `7746`); the project operates no hosted central service. Any parity
claim must carry this qualification; unqualified “full parity” is not claimed.
Both formats support verified decoding and bit-exact lossless export.

**Hardware acceptance:** The `v0.2.5` physical VIM1S owner `test_perf_l2` run recorded `frame_p50=5.05-5.07ms`, `frame_p95=8.64-8.66ms`, `voxel_kib=147.7`, and `rss_mib=42.3` before review-gate polishes. The `v0.2.2` 10-minute / `607s` sustained run recorded `43.8 -> 44.1 C`, peak `44.4 C`, and `94 -> 123 MB` of `1935 MB` RAM. The `v0.3.1` (`e7e85a5`) 60-minute physical VIM1S thermal/memory soak under `L4-14`/`L5-07` is **Verified**: `3606s`, `291/291` passes, zero failures, peak `44.4 C`, and no thermal throttling or unbounded memory leak. See [VIM1S evidence](docs/VIM1S.md).

- **v0.3.1 Plan-10:** Supply crawler convoy orders (`SMAC_ORDER_CONVOY_NUTRIENTS/MINERALS/ENERGY`), yield preview in Orders, `C` stack glyph, `smart_ai` automation, and native save validation.

## What's New in v1.0.0 (Stable)

- **Clean-room POSIX installer:** `tools/install.sh` and `tools/install/smacport-install.sh` verify SHA-256 manifests for all 1,769 GOG Planetary Pack 1.1 files (`--skip-verify` supports alternate retail copies), install a `--prebuilt` binary, generate `smacport.ini` and `launch.sh`, and use atomic staging with failure rollback. Marker-guarded `--uninstall` preserves settings and saves.
- **Physical Khadas VIM1S (`aarch64` NEON), Chiron `--ruleset smac --bench-frames 120`:** `800×600` (4:3): Classic `138.17 FPS` (`7.24 ms`) · Enhanced `131.09 FPS` (`7.63 ms`) · Ultra `87.43 FPS` (`11.44 ms`); `1024×768` (4:3): Classic `101.16 FPS` (`9.89 ms`) · Enhanced `96.08 FPS` (`10.41 ms`) · Ultra `60.92 FPS` (`16.42 ms`); `1280×720` (16:9): Classic `83.36 FPS` (`12.00 ms`) · Enhanced `79.31 FPS` (`12.61 ms`) · Ultra `52.99 FPS` (`18.87 ms`).
- **Original SMAC/SMAX Parity Hardening (20 Audit Rounds):** Tree Farm and Hybrid Forest forest yields and independent/combined terraforming eco-damage reduction; Research Hospital and Nanohospital `+25%` psych, `-1` drone and cumulative genetic plague casualty halving; Genejack Factory `#RULES[11]` drones and mind-control vulnerability; Punishment Sphere mind-control resistance; Space Elevator `+100%` Economy at its host base; Clinical Immortality `+1` Talent at every base. Terrain rules include `#HELPTERRALAND2` rocky+mine+road (`+3`) and mine on mineral resource (`+1` extra), `#HELPTERRASEA2` `#RULES[57]` (`EcoEng2`) sea mining platform bonus, `#RULES[46]` forest-harvest minerals, `#RULES[26]` rough-vs-mobile defense, and `#RULES[53..55]` 2-resource caps (including Thermal Boreholes) before lifting techs.
- **Smoothness Overhaul (20 Rounds):** Non-blocking vsync guard tightened to 2 frames with a phase-preserving deadline accumulator; gentler zoom (`1.0px`), glide (`0.25px`) and velocity (`0.25px`) settle tails; zero-alloc reusable `smac_voxel_cache` bake scratch buffers; cached `sight_map`, pooled `sub_detect_map`, `mini_fb`, `split_fb` and cached entity grid.
- **Lossless Performance Overhaul (20 Rounds, zero quality loss):** `draw_tri()` invariant hoisting and dead fog/shroud/edge-FX skipping; division-free `postfx_scale`, `any_bloom` empty-pass skip, non-vignette row fast path, sight-map particles and 4-thread Linux `postfx` pool (`Threads::Threads`); native `SDL_PIXELFORMAT_RGBA8888` streaming uploads with automatic `RGBA32` fallback, skipping CPU byte-swaps; `soft.c` LUT shader mode 1 and division-free mode 2; `iso_text.c` opaque direct-write row fills.
- **x86_64 real-Chiron, `1024×768` (`--bench-frames 120`):** Classic `4.25ms (235 FPS)` → `3.22ms (311 FPS)` (`+32%`) · Enhanced `5.20ms (192 FPS)` → `4.25ms (236 FPS)` (`+23%`) · Ultra `9.72ms (103 FPS)` → `6.46ms (155 FPS)` (`+51%`).
- Linux `x86_64` Release: `1.0.0`, `0` warnings, `check-clean: clean`, `--replay 60` `bd2acc471cbbc983`; ASan/UBSan/LSan `7/7` targeted render/UI/parity/smoothness tests PASS (`0` leaks, `0` errors).
- Physical Khadas VIM1S (`aarch64` NEON): `1.0.0`, `0`-warning cross-build, `--replay 60` `bd2acc471cbbc983`.
- Windows `x64` (`mingw-w64` + Wine): `1.0.0`, `0`-warning cross-build, Wine `--version` `1.0.0` and `--headless --replay 10` `bd2acc471cbbc983`.
- macOS `arm64` (`AppleClang 21.0` + `sdl2-compat 2.32.74`): `1.0.0`, `0`-warning build, `--replay 60` `bd2acc471cbbc983`.
- Release installer/bundle QA (`tools/package-release.sh`): extracted clean tarball, verified `LICENSE`/`LEGAL.md`/`README.md`, zero proprietary files, `SHA256SUMS` verified, `--replay 10` `bd2acc471cbbc983`, clean missing-data exit, and 5-tick read-only owner-data boot with zero owner-file mutations.

## What's New in v0.6.0

- Clean-room Design Workshop rename, preview and queue switching, with a live `NEEDS PROTOTYPE (+50%)` indicator; Orders unit upgrades, 100% crawler cash-in, artifact link and cash-in, and Psi Gate; unit disband recovers 50% of mineral cost.
- Base Sell Facility (once per turn) and Nerve Stapling (10 turns); Deep Pressure Hull submarine stealth; all 13 remaining Secret Project hooks.
- All four repeatable orbital satellites, including the Space Elevator's 50% build/hurry discount and Defense Pod interception; native save format v12 loads v4–v11 saves.

## What's New in v0.5.0

- **Cinematic HD-2D Graphics Overhaul:** Three live presets via `--graphics classic|enhanced|ultra`, `[video] graphics_mode` in `smacport.ini`, Preferences row 14 "Graphics", and the **`F10`** hotkey.
  - **3D Voxels (`src/render/voxel.{h,c}`):** 2× supersampled anti-aliased `.cvr` rendering, Z-buffer crevice ambient occlusion, Blinn-Phong metallic specular and warm/cool hemisphere shading, and 8-direction unit facing (`src/render/iso.c`).
  - **Terrain, Ocean, Atmosphere & Shadows (`src/render/iso.c`, `src/render/postfx.{h,c}`):** Bilinear terrain and world-sprite filtering with procedural micro-grain; directional hillshading with warm/cool slope tint and cast ridge shadows; deepened ocean bathymetry with animated shoreline surf foam and caustics; bioluminescent xenofungus and monolith/borehole glow; feathered cosmic-indigo fog-of-war; grounded contact shadows and elevated air-unit hover shadows; drifting planet cloud shadows and environmental micro-particles. SIMD (ARM64 NEON / x86 SSE2) and 4-thread quarter-resolution selective map bloom and subtle vignette are confined to the map pane, keeping UI/Datalinks text glare-free.
  - **Weapon-Typed Combat VFX (`src/ui/ui_render.c`):** Glowing laser/plasma beams, parabolic missile/artillery trails, concentric psi-combat distortion rings, planet buster shockwaves, radial sparks, and damped micro-shake.
  - **Clean-Room External HD Pack Loader (`src/fmt/hd_img.{h,c}`, `--hd-pack DIR`):** Zero-dependency pure-C11 bounded `PNG`/`TGA`/`BMP` override loader; no proprietary assets shipped.
- **Physical Khadas VIM1S ARM64 FPS** (`--bench-frames 120`, real owner Chiron):
  - `800×600` (4:3): Classic `140.99 FPS` (`7.09 ms`) · Enhanced `132.90 FPS` (`7.53 ms`) · Ultra `89.48 FPS` (`11.18 ms`).
  - `1024×768` (4:3): Classic `100.00 FPS` (`10.00 ms`) · Enhanced `95.01 FPS` (`10.53 ms`) · Ultra `60.55 FPS` (`16.52 ms`).
  - `1280×720` (16:9): Classic `82.94 FPS` (`12.06 ms`) · Enhanced `79.22 FPS` (`12.62 ms`) · Ultra `53.37 FPS` (`18.74 ms`).
  - Owner Chiron `test_perf_l2` (Ultra): `frame_p50=9.05ms`, `frame_p95=13.56ms`, `frame_p99=47.27ms`, `rss_mib=53.3`, `voxel_kib=158.2 ok`.
- Verified on Linux `x86_64` (`59/59` CTest + owner corpus, `0` warnings, ASan/UBSan/LSan `0` leaks), Windows `x64` (`mingw-w64` + Wine `0.5.0` SMAX Ultra), macOS `arm64` (`AppleClang 21.0`), and physical Khadas VIM1S (`--replay 60` `bd2acc471cbbc983`, `./tools/check-clean.sh` clean).

## What's New in v0.4.1

- Clean-room obfuscated multiplayer legacy v86 `.sav`/`.SC` codec (`src/fmt/sav.{h,c}`, `src/sim/legacy_sav.c`) for SMAC (`moff=83,660`) and SMAX (`moff=84,832`), with a per-chunk zero-preserving transform, duplicate obfuscated header sync, an 8-slot `MFaction` chunk, separate prototype and tail chunks, and 28-queue multiplayer tail framing.
- Verified bit-exact round-trip and `real_sim_roundtrip` across synthetic cases, 16/16 owner `.SC` scenarios, and 6/6 owner `.sav` fixtures, including SMAX 2-human hotseat saves.
- Full Windows `x64` (`mingw-w64`) Release build and Wine verification added alongside Linux `x86_64`, ASan/UBSan/LSan, ARM64 NEON/VIM1S, and macOS `arm64`.

## What's New in v0.4.0

- Full 7-faction human play: `SMAC_SIM_MAX_HUMANS = 7`, `SMAC_INPUT_MAX_PLAYERS = 7`, and `SMAC_INPUT_MAX_DEVICES = 14`.
- Side-by-side split-screen map mode via `--split-screen` or Preferences row 13, "Split Screen", with strict per-faction fog-of-war isolation: zero cross-player leakage and zero simulation RNG mutation. In 1-human play, the second pane provides a wider-zoom overview.
- Optional self-hosted pure-C11 matchmaker/lobby server (`src/net/matchmaker.{h,c}`): `--matchmaker [PORT]` defaults to `7746`, and `--lobby HOST[:PORT]` connects to it. The room table is bounded to 32 rooms, lines to 256 bytes, and rooms expire after a 90-second TTL.

v0.4.0 multi-platform verification will be recorded in release notes; historical verification is listed above and below.

## What's New in v0.3.0 — Original 1999 Immersion & Parity Pack

- Presentation-only audio wires all 19 WAV SFX cues, `voices/*.mp3` tech, facility and faction voiceovers with music ducking, and dynamic faction/screen `.amb` themes (`SMAC_AUDIO_THEME_{START,SET_G..A}`).
- The clean-room `#TAG` parser handles up to 2,048 sections in `Script.txt`/`xscript.txt` and skips metadata directives. Tech quotes, Secret Project blurbs and Planet interludes appear in modal popups; diplomacy gains flavour dialogue.
- Composite `.cvr` voxels assemble chassis, weapon and special ability hardpoints across 44 extended slots and 7 legacy fallbacks. Two-light 11-bit normal lighting preserves faction trim; a bounded <= 1 MiB LRU cache supports live 3D previews in Console, Stack Cards, Base Dock, Design Workshop, Datalinks, Orders and Probe.
- Animated `.flc` leader portraits (`src/ui/portrait_flc.{h,c}`) appear in Diplomacy, Council and Setup with static PCX fallback. Base tabs offer `MAP` / `AERIAL` / `PSYCH`, including an isometric 3D aerial view and Psych Overview; facility/project thumbnails use `facs/`, `projs/` and `techs/` through a 24-slot 96px LRU cache. Secondary chrome adds `council_emblem`, vote bars, `holobook_bg`, `report_icons` and faction crests.
- Opt-in `smart_ai` adds a riot-control facility boost, deficit-targeted former scoring and shared-vendetta diplomacy acceptance bonus; `bugfix_rules` excludes eliminated factions from Council quorum.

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
screen, hotseat up to 7 humans mixed with AI, opt-in QoL/mod VFS overlays/PlusAI/Scient guards,
and peer-hosted LAN / passworded PBEM. Optional side-by-side split-screen
(`--split-screen` or the Preferences toggle) keeps fog of war strictly isolated
per faction. The optional self-hosted TCP matchmaker/lobby server uses
`--matchmaker [PORT]` / `--lobby HOST[:PORT]` (default port `7746`); no hosted
central service is operated by the project. Plaintext and obfuscated multiplayer
legacy v86 `.sav`/`.SC` decoding and bit-exact lossless export are supported and verified.
Mouse and keyboard remain the reference.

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
