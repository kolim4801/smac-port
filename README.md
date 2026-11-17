# smac-port

A clean-room native engine for **Sid Meier's Alpha Centauri** and its **Alien
Crossfire** expansion, targeting **Linux x86_64 and ARM64**. C11 and SDL2, with
CMake/Ninja. Minimum hardware: **Khadas VIM1S**, using GLES2 or software rendering.

**Status: bootstrap planning and public RE survey.** No playable engine, build
instructions or verified game-file compatibility are available yet. The plans below
describe required work; performance limits are targets, not measurements.

## Scope

Both games' rules, content, AI behavior, editors, original customization and media
are required. The owner's verified GOG build and the master feature inventory
define the reference. GOG's Planetary Pack includes both games; exact local build
and asset verification remain blocked on owner-copy intake (**OWN-1**).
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
| [Roadmap](ROADMAP.md) | L0–L5 gates and bounded watchdog slices |
| [Backlog](BACKLOG.md) | Tagged required follow-up work |
| [Decisions](DECISIONS.md) | Binding requirements and design baselines |

## Game data and development

You need your own lawful copy of the game and expansion. No original code, assets,
rules tables, fonts, audio or movies are distributed here. Planned intake verifies
SHA-256 manifests and reads a private user-data copy without modifying the source
installation. Original rules/faction text is interpreted at runtime.

L0 work uses synthetic assets and tests. First-hand RE and real-content slices wait
for OWN-1; physical VIM1S and device tests use OWN-2/OWN-3. New implementation and
helpers must be C11; no Python or C++ core. Use `build/` or `/srv/storage/tmp` and
`TMPDIR=/srv/storage/tmp`, never `/tmp`. One agent writes this repository at a time.
The organizer's live `CHECKLIST.md` supplies watchdog dispatches.

Family projects: `swat3-port`, `isleforge`, `realmrun`. Their notes-first RE and
resource-budget conventions inform this plan; their game-specific features do not
extend this project's scope.

## Licences and independence

New code: [GPL-3.0-or-later](LICENSE). New documentation: [CC BY 4.0](LICENSE-docs).
Those licences do not cover the proprietary game or cited third-party works.
This independent interoperability project is not affiliated with or endorsed by
Firaxis Games, Electronic Arts, 2K or GOG. See [LEGAL.md](LEGAL.md).
