# smac-port

A clean-room native engine for **Sid Meier's Alpha Centauri** and its **Alien
Crossfire** expansion, targeting **Linux x86_64 and ARM64**. C11 and SDL2, with
CMake/Ninja. Minimum hardware: **Khadas VIM1S**, using GLES2 or software rendering.

**Status (2026-12-07).** All 10 C11 modules (`core`, `platform`, `render`,
`input`, `vfs`, `fmt`, `rules`, `sim`, `ui`, `audio`) are implemented. Verification
covers 52 host x86_64 CTest targets in each of Release and ASan, an ARM64
cross-build with `qemu-aarch64` (43/43 non-display/non-perf tests plus `--replay 60` (`bd2acc471cbbc983`)),
and MSI Claw `1920x1200@120Hz` Wayland/GLES2 handheld testing.

**Scope qualification:** local hotseat for up to 6 humans mixed with AI, plus
lossless plaintext legacy v86 `.sav`/`.SC` interchange. **No online/network
multiplayer server, no split-screen, no remote/PBEM modes, no 7th human.**
Any parity claim must carry this multiplayer scope qualification; unqualified
“full parity” is not claimed.

**Hardware acceptance:** `L4-14` and `L5-07` physical VIM1S workload and sustained
thermal/memory telemetry remain **Pending physical VIM1S power-on** (`vim1s`
`[OFFLINE]`). Earlier `L0-6` VIM1S KMSDRM/replay bring-up, ARM64 `qemu-aarch64`
verification and MSI Claw Wayland/GLES2 checks are complete; they do not close
the pending physical-board gates. See [VIM1S evidence](docs/VIM1S.md).

## Build and test

```sh
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure
```

## Scope

Both games' rules, content, AI behavior, editors, original customization and media
are required. The owner's verified GOG build and the master feature inventory
define the reference. GOG's Planetary Pack includes both games.
[GOG edition](https://www.gog.com/en/game/sid_meiers_alpha_centauri),
[survey and evidence limits](docs/formats/research-notes.md).

Owner-approved additions are full touch play, controller access to every screen,
and hotseat for up to six humans with AI factions mixed in. Mouse and keyboard
remain the reference. Hotseat uses one shared screen; only the active player's
adopted device is authoritative. **Multiplayer scope is local hotseat only**:
no split screen, networking or online play. Original remote/PBEM modes and any
seventh-human capability are explicitly outside this owner-defined scope.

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

You need your own lawful copy of the game and expansion. No original code, assets,
game strings, rules tables, fonts, audio or movies are distributed here. Intake
verifies SHA-256 manifests and reads a private user-data copy without modifying the
source installation. Original rules/faction text is interpreted at runtime.

Public host tests use synthetic assets; owner-corpus checks are opt-in and private.
First-hand format RE uses the verified owner copy. Physical VIM1S and device tests
use OWN-2/OWN-3. New implementation and
helpers must be C11; no Python or C++ core. Use `build/` or `/srv/storage/tmp` and
`TMPDIR=/srv/storage/tmp`, never `/tmp`. One agent writes this repository at a time.

Family projects: `swat3-port`, `isleforge`, `realmrun`. Their notes-first RE and
resource-budget conventions inform this plan; their game-specific features do not
extend this project's scope.

## Licences and independence

New code: [GPL-3.0-or-later](LICENSE). New documentation: [CC BY 4.0](LICENSE-docs).
Those licences do not cover the proprietary game or cited third-party works.
This independent interoperability project is not affiliated with or endorsed by
Firaxis Games, Electronic Arts, 2K or GOG. See [LEGAL.md](LEGAL.md).
