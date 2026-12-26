# Decision log

Baseline date: **2026-11-17**. “Binding” entries restate owner/repository instructions.
“Design baseline” entries specify this plan's implementation approach; they do not
claim additional owner approvals. Changes must record rationale and affected
acceptance criteria. New product additions require explicit owner approval first.

| ID | Status / origin | Decision and consequence |
|---|---|---|
| D-001 | Binding — AGENTS 1, LEGAL §§1–5 | Independent clean-room implementation. Facts-only RE notes; no original code, decompiler output, game data/assets or community implementation imports. Public synthetic fixtures; private owner-derived verification material stays outside git/releases. |
| D-002 | Binding — owner scope / AGENTS 2 | Both Alpha Centauri and Alien Crossfire required. Owner's hash-identified GOG copy plus MASTER-PLAN §1 define parity. Preserve distinct base/expansion behavior. Public survey is provisional until OWN-1 inventory freeze. |
| D-003 | Binding — owner 2026-11-17 / AGENTS 2–3 | Additions freeze: **full touch, full controller access and hotseat up to six humans only**. Mouse/keyboard remains reference. Every screen, editor and text field must be usable touch-first and pad-only. No new balance, content, AI improvements or other gameplay features without an owner-approved entry before work. |
| D-004 | Binding — owner local-only requirement / AGENTS 3 | One shared-screen hotseat session, up to six humans plus original-rule AI slots. Only the active human's adopted device/seat is authoritative; other devices ignored before UI dispatch. No split screen, networking stack or online play. Original TCP/IP/IPX, modem/serial, remote simultaneous modes, network chat/voice and PBEM transfer are historical inventory, outside this scope. The six-human cap is an explicit limit, not a claim about the original maximum. |
| D-005 | Binding — AGENTS 4, owner constraints | C11 only; SDL2; CMake + Ninja; clang/gcc. No C++ core, no Python for any code/tool/script. Future helpers are C11. New dependencies need written size/licence justification here before adoption. Build in repo `build/` or `/srv/storage/tmp`, with `TMPDIR=/srv/storage/tmp`; never `/tmp`. |
| D-006 | Binding budget policy; initial numbers are this planning baseline | VIM1S is minimum hardware. MASTER-PLAN §7 sets memory, cold-load, turn, render and media acceptance limits. Native cgroup-limited ARM proxy first, real VIM1S confirmation at gates. Values are unmeasured targets, not results. Any regression against a budget requires an owner-approved decision; no quiet relaxation or feature reduction. |
| D-007 | Binding — AGENTS 6 | Turn resolution is a pure function of saved state and ordered inputs; combat RNG is seedable. Persist rules identity, RNG and phase; stable arithmetic/order and cross-architecture replays from L0. Wall time, rendering and audio cannot influence outcomes. |
| D-008 | Binding — LEGAL §6 | New code: **GPL-3.0-or-later** ([LICENSE](LICENSE)); new documentation: **CC BY 4.0** ([LICENSE-docs](LICENSE-docs)). Those licences do not apply to the proprietary game or cited third-party material. |
| D-009 | Binding — owner data pipeline / LEGAL §2 | Runtime data comes from the owner's copy, hash-verified and kept outside the repo. Original install is immutable; import to a user data location. Interpret original rules/faction/text data; never maintain a replacement hardcoded tech tree or content fork. User modifications get distinct fingerprints. |
| D-010 | Design baseline — MASTER-PLAN §§3–5 | Modules `core,platform,render,fmt,sim,rules,ui,input,vfs,audio`; semantic commands shared by all input methods. SDL2 GLES2 on ARM, first-class software fallback, presentation isolated from sim. Physical-input identity is an early correctness gate, not assumed solved by SDL2. |
| D-011 | Design baseline — persistence / full parity | Versioned canonical native state plus independently documented original save/map/scenario import and export. Explicit data fingerprints and migration rules. Unknown/lossy mappings fail visibly; no raw C-struct persistence. Native save success alone does not satisfy original interoperability. |
| D-012 | Binding legal limits | No optional runtime codec libraries bundled; no static LGPL linkage. Extraction dependency selection remains OPEN-002. Dependencies require licence, size and ARM viability evidence as specified below. Missing media cannot count as complete parity. |
| D-013 | Binding — AGENTS 7–9 / task constraints | One writer/agent per repo. Watchdog slices ≈35 tool calls maximum including checks. Before every commit, the hook reviews the staged diff via `/usr/local/bin/aio-review-gate` (`gemini-flex -> codex-oauth -> openai-flex -> agy`). A confirmed `VERDICT: FAIL` blocks the commit. API outages warn and allow the commit. |
| D-014 | Design baseline — evidence handling | Do not install unofficial fixes or adopt new AI/balance as reference behavior. Record manual/executable/patch disagreements under OPEN-013. Resolve observable parity against the identified owner build; behavior changes beyond scope need owner decision. |
| D-015 | **Approved baseline (OPEN-008/010) — Media decoders** | Decode both `.wve` (`SCHl` EA TQI/ADPCM) and GOG `voices/*.mp3` (154 MPEG-2 Layer III files at 22.05 kHz) via runtime `dlopen()` of system `libavformat`/`libavcodec`/`libavutil` (`swat3-port`/`realmrun` precedent), with zero bundled or vendored codec libraries, zero static LGPL linkage, and a compile-time/runtime fallback for musl-static smoke builds (consistent with D-012 and LEGAL §6). Decode `.flc` (`0xAF12`) in native C11. Verify all 154 owner MP3s, 61 WVE files, and runtime dependency metrics before L4. |
| D-016 | **Approved baseline (OPEN-009) — Fonts** | Use runtime `dlopen()` of system `libfreetype`/`libSDL2_ttf` (`realmrun` precedent) to load `ALPHC___.TTF` and `arialn*.ttf` from the owner VFS only for 1:1 Win32 glyph and layout metrics. Zero bundled fonts or static LGPL linkage. Static musl builds fall back gracefully in headless mode. |
| D-017 | **Approved baseline (OPEN-014) — Input authority** | Use one shared `mouse+kb` seat, one `touch` seat and per-instance `SDL_GameController` seats. Multi-human hotseat (`2..6` humans) will enforce an explicit hotseat lock disabling mid-turn and boot-time controller auto-adoption when match setup, turn handover and seat-adoption UI are wired at L3-SIM/L5-UI. Distinguishing individual physical keyboards is outside SDL2-only scope unless a Linux evdev backend is approved later. |
| D-018 | **Approved baseline — 1:1 Reference Comparison Harness** | Run black-box 1:1 parity probes and screenshot/save comparisons outside git against the owner's GOG install. Use the primary native-x86_64 Wine + Xorg-dummy rig on `aio-rs` (`/srv/storage/tmp/smac-mint/`) and a Mac Lima x86_64 comparison VM (`limactl` on the paired Mac via `aio-remote exec mac`, following `~/isle-vm/isle-x64.yaml`). |
| D-019 | **Approved update (v0.2.0) — Opt-In QoL, Mods, PlusAI & Scient Guards** | Keep classic 1999 defaults (`0`) and `--replay 60` determinism (`bd2acc471cbbc983`) unchanged while providing opt-in PRACX map QoL, CRT/LCD shaders, UI scaling, rolling AutoSave, `F12` PPM capture, quick-orders radial, controller cheat-sheet, 16-layer read-only `Mods/` VFS overlays + 48-faction setup, `--smart-ai` (`PlusAI`), and `--bugfix-rules` (Scient guards) in `SMACSIM` v11 (`v4..v10` backward compatible). Zero mod assets bundled. |
| D-020 | **Approved update (v0.2.0) — Peer-Hosted LAN & PBEM Multiplayer** | Extend `D-004` with the companion `smac_net` static library supporting offline passworded `.smacpbem` turns (`SMACPBEM`) and peer-hosted LAN TCP `7744` / UDP `7745` (`SMM1`) with turn-sync hash verification (`desync_detected`). Bound by the 6-human cap; no central authentication/matchmaking server, no split-screen. |
| D-021 | **Approved update (v0.2.0) — Windows x64 & macOS arm64 Portability** | Keep Linux `openat2`/`O_PATH` verification untouched in `src/vfs/vfs.c` while compiling `src/vfs/vfs_portable.c` (POSIX/Darwin/Win32), Darwin `.dylib` + `_DARWIN_C_SOURCE` compatibility, and `mingw-w64` Windows `x64` (`SDL2.dll` + system DLLs only, `-static-libgcc`, `SDL_MAIN_HANDLED`) on non-Linux targets. |
| D-022 | **Approved update (v0.2.1) — Analyzer Hardening, Cross-Platform Fixes & VIM1S Smoke** | Fix net, PBEM, `vfs_portable`, SmartAI, and QoL edge cases across regression suites; update board status for physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) where v0.2.1 smoke checks are verified (`--version` `0.2.1`, `--headless --ticks 60`, `--replay 300` `bd2acc471cbbc983`, `--smart-ai --bugfix-rules`, live Panfrost Wayland GLES2 `backend gles2 @ 1024x768`, `43.8 -> 44.3 C`, `72 -> 106 MB` / `1935 MB` RAM) while keeping 60-minute sustained thermal/memory acceptance under `L4-14`/`L5-07` explicitly open. |
| D-023 | **Approved update (v0.2.2) — Win32 Mount-Point VFS Fix & VIM1S Owner/10-Min Verification** | Update `vfs_win32_check_dir_handle` (opening each directory handle atomically with `FILE_FLAG_OPEN_REPARSE_POINT` and `GetFileInformationByHandle` to reject Windows symlinks, junctions `0xA0000003`, and in-tree reparse points without TOCTOU or `FindFirstFileA` trailing-slash issues, while permitting Wine mount points), use portable `remove()` in `tests/test_pbem.c`, verify Wine real GOG SMAC/SMAX + PBEM round-trip, and record physical Khadas VIM1S owner-corpus benchmarks (`test_perf_l2` `p50=19.92ms`, `p95=21.28ms`, `p99=169.17ms` cold spike, `rss_mib=34.9`; live Panfrost Wayland GLES2 `smac`/`smax`) plus 10-minute (`607s`, `60/60` iterations, `43.8 -> 44.1 C`, `94 -> 123 MB` / `1935 MB` RAM) sustained verification while keeping 60-minute sustained soak under `L4-14`/`L5-07` explicitly open. |
| D-024 | **Approved update (v1.0.3) — Win32 Dynamic libav Loading, Movie Cap/Ending Routing & SMAX Edge-Case Parity** | Enable optional runtime `LoadLibraryExA` `libav*` loading (`src/fmt/av_dl.c`) and explicit unavailable-decoder CTest coverage (`mp3_unavailable`/`wve_unavailable`) on Windows x64 and Linux without bundling LGPL DLLs; raise WVE movie source limit to 64 MiB (`SMAC_MOVIE_MAX_SOURCE_BYTES`) fixing `opening.wve`/`openingx.wve`/`open.wve` while keeping FLC at 16 MiB; fix Transcendence, Progenitor (`close_ct`/`close_us`), and Time ending movie routing; and harden SMAX victory, diplomacy, savegame, and borehole yield edge cases. Built-in decoder fallbacks for environments without runtime `libav` (Windows without `libav*` DLLs and static-musl Linux builds) remain explicitly open with safe `SMAC_MP3_ERR_UNAVAILABLE`/`SMAC_WVE_ERR_UNAVAILABLE` fallback. |

For each dependency, record package/version, purpose, licence and redistribution
obligations, loading mode, transitive dependencies, and stripped and installed sizes
on x86_64 and ARM64. Demonstrate ARM viability with memory and CPU measurements.
Record offline availability, missing-library behavior, alternatives and owner
approval where required. Baseline approval does not substitute for this evidence.

### Dependency evidence

**D-015 — Runtime media libraries.** The following Slices 1–2 (`L1-14b/c`, `L1-17`) metrics
were observed on Debian 13 `amd64`. Installed sizes are package sizes, and
transitive library counts were obtained with `ldd`.

| Package | Installed version | Installed size (KiB) | Transitive libraries |
| --- | --- | ---: | ---: |
| `libavcodec61` | `7:7.1.5-0+deb13u1` | 16,613 | 95 |
| `libavformat61` | `7:7.1.5-0+deb13u1` | 3,047 | 135 |
| `libavutil59` | `7:7.1.5-0+deb13u1` | 1,252 | 21 |

The system shared libraries (LGPL-2.1-or-later) load strictly at runtime:
libraries are first opened with dlopen(..., RTLD_NOW | RTLD_LOCAL) for symbol,
ABI major/minor (runtime minor >= build minor), and decoder compatibility
verification (unloading cleanly via dlclose() on rejection), and only pinned
with RTLD_NODELETE once compatibility succeeds. The port has zero bundled
codecs, zero static linkage to these libraries, and zero DT_NEEDED references
to them. Slice 1 measured ~26.4 MiB host x86_64 VmRSS with `libavutil` and
`libavcodec` loaded, within MASTER-PLAN §7's 192 MiB steady limit. Keeping the
verified libraries mapped prevents repeated transitive library initialization
leaks and reload churn across voice clips while keeping full LeakSanitizer
active without suppression files.

`libavutil` and `libavcodec` decode GOG `voices/*.mp3` using the `"mp3"` or
`"mp3float"` decoder. `libavutil`, `libavcodec`, and `libavformat` stream GOG
`movies/*.wve` via the `"ea"` demuxer, `"eatqi"` video decoder, and `"adpcm_ea"`
audio decoder. `smac_av_load_all` validates compatibility before pinning the
libraries with `RTLD_NODELETE`. If the required `libav*` headers or runtime
`.so` files are absent, the corresponding availability check
(`smac_mp3_available` or `smac_wve_available`) returns `0`, and valid inputs
return `SMAC_MP3_ERR_UNAVAILABLE` or `SMAC_WVE_ERR_UNAVAILABLE`, respectively,
without crashing or leaking resources.

A native C11 replacement would duplicate MP3 and EA TQI/ADPCM codecs in the
repository. Dynamic loading reuses OS-maintained packages without incurring
codec redistribution obligations for the port. Target ARM64 installed sizes
and sustained VIM1S CPU and memory measurements remain open under
`OWN-2`/`L4-14`.

**D-016 — Runtime font library.** The following metrics were verified on
Debian 13 `amd64`.

| Package | Installed version | Installed size (KiB) | Transitive `ldd` entries |
| --- | --- | ---: | ---: |
| `libfreetype6` | `2.13.3+dfsg-1+deb13u2` | 963 | 9 |

The `libfreetype.so.6.20.2` shared library is 826 KiB (845,736 B). The nine
`ldd` entries include seven shared library dependencies (`zlib`, `bzip2`,
`libpng16`, `libbrotlidec`, `libbrotlicommon`, `libm`, and `libc`).

FreeType is licensed under the FTL or GPL-2.0-or-later. The port loads it
strictly at runtime via `dlopen("libfreetype.so.6", RTLD_NOW | RTLD_LOCAL)`.
It resolves the required symbols and checks that `FT_Library_Version`
reports a version at least 2.13.3 and at least as new as the build headers before pinning the
library with `RTLD_NODELETE`. The port has zero bundled fonts and zero static
or `DT_NEEDED` linkage to FreeType.

Pure-C11 SFNT preflight lives in `src/fmt/ttf.{h,c}`. If FreeType is absent,
`smac_ttf_available() == 0` and valid fonts return
`SMAC_TTF_ERR_UNAVAILABLE`. Dynamic loading uses the OS-maintained FreeType
package with externally supplied fonts, so the port avoids bundling FreeType,
HarfBuzz, or font files. Target ARM64 installed size and VIM1S CPU and memory
measurements remain open under `OWN-2`/`L4-14`.
