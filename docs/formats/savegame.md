# Savegame (.sav) — status: minted SMAC/SMAX/hotseat fixtures; initial structural observations (2026-11-27)

Provenance/build context: owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest committed as 8e1a4c8).

## Observations (2026-11-17)

- The installation ships **no `.sav` file**: `app/saves/` contains only an
  empty `auto/` directory created at install time. The GOG portable layout
  (`app/`) therefore designates `app/saves/` (auto-save `app/saves/auto/`) as
  the save target; classic installs used the game root.
- Original-format probing requires saves minted by the original executables
  (`terran.exe` 3190840 B, `terranx.exe` 3084288 B present in the tree).

## Wine bring-up on aio-rs (2026-11-17, first-hand) — rig status

A full wine/Xorg mint rig was built and debugged on aio-rs
(work dir `/srv/storage/tmp/smac-mint/`: `boot.sh`, `act.sh`,
`xorg-dummy.conf`, game copy of the owner tree, wineprefix `pfx`).
Facts established first-hand (all log lines verbatim in `x.log` there):

1. **Both exes are 32-bit Win99 DirectDraw games and boot under wine-10.0**
   once 32-bit GL exists (`apt install libgl1:i386 libglx-mesa0:i386`;
   i386 foreign arch already present). Without GL, `err:wgl:init_opengl
   OpenGL support is disabled` → ddraw cannot attach → game dies with
   `Unhandled page fault on read access to 0000009C at address 005F7E90`
   (a null-deref inside the game image, NOT copy protection).
2. **Startup crash root cause (vanilla exes):** the game calls Win32
   `ChangeDisplaySettings` for 800x600x8bpp very early. On a 24 bpp
   X server wine cannot switch depth:
   `err:system:NtUserChangeDisplaySettings Changing "\\.\DISPLAY1"
   display settings returned -2` → the game dereferences the null mode
   pointer → the 0x5F7E90 fault. So vanilla `terran.exe`/`terranx.exe`
   need an X screen that is already 800x600 **8 bpp**, but 8 bpp screens
   have no GLX visual — the two requirements conflict on stock X11.
3. **XF86VidMode trap:** on Xorg-dummy, wine's xf86vm backend aborts
   (`dlls/winex11.drv/xvidmode.c:164: xf86vm_free_modes: Assertion
   'modes[0].dmDriverExtra == sizeof(XF86VidModeModeInfo *)' failed`).
   Disabling the extension in xorg.conf is ignored by the dummy driver;
   the working fix is the wine registry value
   `HKCU\Software\Wine\X11 Driver /v UseXVidMode /t REG_SZ /d N`.
   Then RandR is used (mode list verified via xrandr).
4. **Xvfb at `800x600x8`**: no crash (mode request equals current mode),
   but no GLX → wined3d/ddraw cannot render (screen stays black, game
   process alive). Confirms fact 2's conflict.
5. **Wine virtual desktop** (`wine explorer /desktop=…`): the game
   process exits silently (<15 s, empty log, no fault); notepad control
   in the same setup works. Not pursued further.
6. **GOG's shipped compatibility layer is PRACX v1.11** (`__support/app/`):
   `terranx_PRACX.exe`/`terran_PRACX.exe` (patched launchers),
   `ddraw.dll`+`prac.dll` (a modern **D3D9-based** DirectDraw wrapper —
   strings show `ForceD3D9On12`, `ResolutionScale`,
   `DirectDraw::hookDDrawWindowProc`, `RestoreDisplayMode`), and
   `pracxpatch.exe`, which also patches `terranx_mod.exe` (Thinker) —
   direct confirmation of the research-notes §3 Thinker lead.
   With `terranx_PRACX.exe` the 0x5F7E90 page fault is GONE; the process
   exits after the same `-2` mode-set failure (PRACX reads
   `Alpha Centauri.ini`, see below, and v1.10 "use current rather than
   registry display settings" hints it can run at the current mode).
7. **Game-side config file `Alpha Centauri.ini`** (written by the game on
   first run into the game root; GOG template in `__support/app/`):
   `[PREFERENCES] ForceOldVoxelAlgorithm`, `[Alpha Centauri] ds3d/eax/
   DirectDraw=1|0` — the widescreen .bat files toggle `DirectDraw` around
   the exe launch. PRACX reads options from this ini (v1.08 adds
   `MoviePlayerCommand`; v1.07 ALT+ENTER toggles windowed).
8. **GOG installer registry keys** (from `goggame-1207658936.script`):
   `HKLM\Software\Firaxis Games\Sid Meier's Alpha Centauri\1.00.000` and
   `…\Sid Meier's Alien Crossfire\1.06f` (path value) — version tags
   1.00.000 (base) / 1.06f (SMAX) are the game's own build ids.
9. `err:mmdevapi:init_driver No driver from L"null" could be initialized`
   occurs with wine `Drivers/Audio=null` — audio backend needs a real
   choice (pipewire/pulse or dsound fallback via ini `ds3d=1`) before
   hotseat voice-critical paths matter; not blocking map/save flow.

## Minted fixtures & structural observations (2026-11-27)

1. **Rig corrections enabling save minting on `aio-rs`:**
   - The shipped `ddraw.dll` in the game folder is DDrawCompat, which aborts under
     Wine (`WINEDLLOVERRIDES="ddraw=b"` forces Wine's builtin `ddraw` cleanly).
   - The settings file is capital-`I` `Alpha Centauri.Ini` (`__support/app/`
     template); keeping only `Alpha Centauri.Ini` with `DirectDraw=0` and
     `DisableOpeningMovie=1` avoids case-collision stale INI reads.
   - Running inside `wine explorer /desktop=smac,1024x768` under a persistent
     daemon keeps `terranx_PRACX.exe`, `terran_PRACX.exe`, AND vanilla
     `terranx.exe`/`terran.exe` (`DirectDraw=0`, builtin `ddraw`) running
     stably at `1024x768` without crashing. (Earlier `<15s` desktop exits were
     shell child cleanup after non-daemon commands returned.)
   - Pressing `Ctrl+S` opens the native `SAVE` dialog; entering the save name
     and confirming with `Return` writes `.SAV` files directly to `saves/`
     (with single-player autosaves in `saves/auto/`).
   - In `HOTSEAT/EMAIL MULTIPLAYER`, confirming that `SAVE` dialog performs
     Save-and-Exit; reloading a passwordless hotseat turn re-displays the
     player curtain prompting `"Set Password or Press ENTER:"`, enabling
     controlled comparison saves after reload (with exact same-filename reload
     controls deferred to a follow-up `L1-09` slice).
2. **Six verified fixtures** (stored outside git under
   `/srv/storage/games/smac-port/fixtures/`, SHA-256 recorded in
   [manifests/fixtures-sav.sha256](../../manifests/fixtures-sav.sha256)):
   - SMAC (`terran_PRACX.exe`, Standard Quick Start): `smac_t1_pre.sav` (MY 2101,
     `196,490` B) and `smac_t2_post.sav` (MY 2102, `196,594` B; `2,909` changed
     bytes over common prefix).
   - SMAX (`terranx_PRACX.exe`, Standard Quick Start): `smax_t1_pre.sav` (MY 2101,
     `287,148` B) and `smax_t2_post.sav` (MY 2102, `287,200` B; `1,795` changed
     bytes over common prefix).
   - SMAX 2-human hotseat (`Tiny Planet`, MY 2101, reload/save comparison pair):
     `smax_hotseat_2p_nopw.sav` (`212,506` B) and `smax_hotseat_2p_pw.sav`
     (`212,506` B, saved after reloading `smax_hotseat_2p_nopw` and entering
     a Player 1 curtain value).
3. **Observed structural facts (prose only):**
   - **Header signature across minted fixtures:** All six minted GOG v1.1 /
     PRACX fixtures (both SMAC and SMAX) begin with the 8-byte ASCII signature
     `TERRAN` followed by `NUL` and `0x1A`, then a 32-bit little-endian version
     integer (`86`) at byte offset `8`. Older releases, expansions, or scenario
     saves may carry different version values and remain to be sampled in a
     follow-up `L1-09` slice.
   - **Header layout split:** In the four minted SMAX saves, UTF-16LE save-path
     metadata starts directly after the version integer at offset `12`, whereas
     the two minted SMAC saves place binary header words at offset `12` and
     narrow-character save-path text later in the header.
   - **Hotseat reload comparison (`smax_hotseat_2p_nopw` vs `_pw`):** Comparing
     these identically sized (`212,506`-byte) saves shows `63` differing byte
     positions distributed across header save-path strings, header metadata words,
     one localized `14`-byte span in the body, and trailing footer bytes. No
     byte range is attributed to filename, timestamp, or curtain state alone
     until a matched same-filename reload control is collected in a follow-up
     `L1-09` slice.
4. **Remaining unknowns:**
   - Password and curtain byte bounds await a same-filename reload control;
     password curtain prompt validation remains a separate UI policy.
   - Vanilla vs PRACX save-file identity check.
   - Per-faction economy, tech, and diplomacy fields in the `8,380`-byte SMAC
     and `8,396`-byte SMAX faction state blocks, the exact RNG seed offset, and
     the remaining `VEH` and `BASE` fields.

## Verified v86 Container & Record Layout (2026-12-03)

The uncompressed container is shared by `.sav` savegames and `.SC` scenarios.
It starts with `TERRAN\0\x1A` followed at offset `8` by little-endian
`u32 version = 86`. Here, `moff` is the absolute embedded map offset.

| Variant | `hshift` | `moff` | `BASE` size |
| --- | ---: | ---: | ---: |
| SMAC single-player | 0 | 79,372 | 304 B |
| SMAC obfuscated multiplayer | 0 | 83,660 | 304 B |
| SMAX single-player | 796 | 80,420 | 308 B |
| SMAX obfuscated multiplayer | 796 | 84,832 | 308 B |

The SMAX shift consists of a 512-byte UTF-16LE save-path prefix after the
version and a 284-byte header block. Header fields are little-endian `u32`
values at the following offsets relative to `hshift`.

| Offset | Field | Verified flags |
| ---: | --- | --- |
| +12 | `game_flags` | |
| +16 | `game_rules` | `0x00004000` controls the 10,144-byte trailing history block |
| +20 | `game_more_rules` | |
| +60 | `scenario_flags` | `0x00000040` marks the 256-byte scenario path prefix in `.SC` trailers. `0x10000000` marks obfuscated multiplayer. |
| +68 | `total_num_vehicles` (`nv`) | |
| +72 | `total_num_bases` (`nb`) | |
| +80 | `turn_current` | |
| +84 | `year_current` | |

In non-obfuscated SMAC and SMAX files, seven `MFaction` metadata records
start at `moff - 10,080` with a stride of 1,436 bytes. Each record has
24-byte fields for `filename` at `+0`, `search_key` at `+24`,
`leader_name` at `+48`, and `leader_title` at `+72`. Its 40-byte
`formal_name` starts at `+896`.

The embedded `TERRANMAP` payload starts at `moff` with a 2,724-byte header
that omits the 15-byte standalone `.MP` prefix. The header is followed by
`area_tiles * 44` bytes of tiles and `((abstract_x + 1) / 2) * abstract_y`
bytes of abstract area, using integer division.

Non-obfuscated SMAC and SMAX files have the following sections immediately
after the map, in file order.

1. A 16,000-byte fixed block.
2. Little-endian `u32 replay_bytes` followed by `replay_bytes` bytes.
   The byte count is a multiple of 8.
3. `128 * 28` bytes of continent records.
4. A 30,720-byte prototype block comprising `512 * 52` bytes of prototypes
   and 4,096 additional bytes.
5. `nv * 52` bytes of `VEH` records. Each record has `i16` coordinates
   at `+0` and `+2`, `u32 state` at `+4`, `u16 flags` at `+8`,
   `i16 unit_id` at `+10`, `u8 faction_id` at `+14`, `u8 order` at
   `+17`, and `i16 home_base_id` at `+46`.
6. `nb * (304 | 308)` bytes of `BASE` records, using the variant's record
   size. Each record has `i16` coordinates at `+0` and `+2`,
   `faction_id` at `+4`, `faction_id_former` at `+5`, `pop_size` at
   `+6`, and `name[25]` at `+19..43` inclusive.
7. An exact-length trailer of
   `604 + 52 + (has_scenario_path ? 256 : 0) + (has_history_block ? 10144 : 0) + (is_smax ? 32 : 0)`
   bytes, ending with a four-byte little-endian `u32` footer.

`smac_sav_decode` requires exact full-file plaintext framing and fails closed
on obfuscated multiplayer saves (`scenario_flags & 0x10000000`). For obfuscated
SMAX saves, `smac_sav_peek_header` performs a zero-allocation, read-only peek at
the plaintext header and embedded map prefix at offset `84,832`; the post-map
body is outside the scope of the peek. Both APIs currently fail closed on
obfuscated SMAC multiplayer saves. The verified format below resolves the
`OPEN-006` and `OPEN-017` obfuscated multiplayer cipher and framing questions;
it does not by itself change those APIs.

## Verified v86 obfuscated multiplayer container

The plaintext prefix contains the `TERRAN` signature and version 86, with the
796-byte SMAX shift described above. A plaintext game header of 796 bytes in
SMAC or 920 bytes in SMAX precedes the obfuscated sections. When
`scenario_flags & 0x10000000` is set, an additional block precedes the faction
state block: 4,288 bytes in SMAC or 4,412 bytes in SMAX. It consists of a
duplicate obfuscated game header (796 or 920 bytes respectively), followed by
blocks of 3,296, 4 and 192 bytes for the session. The embedded map consequently
starts at `moff = 83,660` in SMAC multiplayer and `moff = 84,832` in SMAX
multiplayer.

The eight-slot `MFaction` array is one 11,488-byte obfuscated chunk, with eight
1,436-byte records. It starts at `moff - 11,520` and ends 32 bytes before the
embedded map. Playable factions 1 through 7 begin at offset 1,440 within the
chunk (1,436 plus 4 bytes), or `moff - 10,080`.

### Per-chunk transform

SMAC and SMAX use the same transform. The underlying chunk helper pads `len` bytes to
`len + (len & 1)` bytes, with a trailing zero byte written when the length is
odd. Reading consumes `(len + 1) & ~1` bytes and discards the trailing pad byte
when `len` is odd. Every v86 `.sav`/`.SC` section is even-sized, including
`replay_bytes`, which is strictly a multiple of 8. Therefore valid v86 files
contain no odd-length padding, and the codec rejects replay lengths that are
not multiples of 8.

Two 8-bit running keys both reset to `0x80` at the start of each chunk. For each
two-byte pair, in order from zero through `(padded_len / 2) - 1`, the first key
increments modulo 256 and the second decrements modulo 256, giving `0x81`,
`0x82`, ... and `0x7F`, `0x7E`, ... respectively. For each byte `x` and its
corresponding key `k`, replace `x` with `x ^ k` only if `x != 0` and
`(x ^ k) != 0`. Thus zero and the key value remain unchanged; the transform is
a bijection and exactly self-inverse. Each transformed pair `(a', b')` is
stored on disk in swapped order `(b', a')`.

### Map, subsequent chunks and tail

The embedded map from `moff` through `map_end` is plaintext. After `map_end`,
the following sections are independently obfuscated chunks, in order:

| Section | Unpadded size |
| --- | ---: |
| Fixed block | 16,000 B |
| `replay_bytes` | 4 B |
| Replay data, when nonzero | `replay_bytes` B |
| Continents | 3,584 B (`128 * 28`) |
| Prototypes | 26,624 B (`512 * 52`) |
| Prototype tail | 4,096 B |
| Vehicles, when `nv > 0` | `nv * 52` B |
| Bases, when `nb > 0` | `nb * (304 \| 308)` B |

The leading scenario chunks are individually obfuscated: the optional
256-byte `scenario_path`, the 256-byte `scenario_subpath`, and the 152-byte
scenario parameters. When header extension flag bit `0x20` is set at byte offset
796 in SMAC or 1,716 in SMAX, the tail has `(base_tail - 12) + 9,536` bytes
before the queues. The extra 9,536 bytes comprise four obfuscated chunks of
9,216, 256, 32 and 32 bytes.

Next are 28 plaintext variable-length message queues: seven per-faction and
21 pairwise. Each queue has a `u32 count`, followed by `count` items, each
containing `u32 kind`, `u32 byte_len`, and `byte_len` bytes. The final 236
bytes comprise 224 bytes of obfuscated multiplayer state chunks, 8 plaintext
bytes, and a 4-byte plaintext `footer_tail_u32`.

The bounded C11 reader was verified on 16/16 owner `.SC` scenarios and 6/6
minted `.sav` fixtures on x86_64 and ARM64.
See [sav.h](../../src/fmt/sav.h), [sav.c](../../src/fmt/sav.c), and
[test_sav.c](../../tests/test_sav.c).
Because SMAC and SMAX share the identical 12-byte `TERRAN` v86 header,
`smac_sav_decode` and `smac_sav_peek_header` both take an explicit
`smac_sav_variant` (`SMAC_SAV_VARIANT_SMAC` or `SMAC_SAV_VARIANT_SMAX`)
corresponding to the separate original executables.

## Breakthrough (2026-11-17, slice L1-SAV-WINE): game boots & plays headlessly

Working launch recipe (all verified first-hand, rig
`/srv/storage/tmp/smac-mint/`, launcher `runpracx.sh [xp|bp]`):

1. `Alpha Centauri.ini` in the game root (CRLF) is THE switch. The GOG
   `terranx_widescreen.bat` proves it: widescreen path = `DirectDraw=0`.
   Working file (rig game root):
   `[PREFERENCES] ForceOldVoxelAlgorithm=1` /
   `[Alpha Centauri] ds3d=0 eax=0 DirectDraw=0 DisableOpeningMovie=1` /
   `[PRACX] ScreenWidth=1024 ScreenHeight=768 WindowWidth=1024
   WindowHeight=768 Disabled=0`.
   With `DirectDraw=0` + `DisableOpeningMovie=1` + PRACX exe there is
   **no 800x600x8 mode-set at all** — the earlier `-2`
   (DISPCHANGE_FAILED → 0x5F7E90 null-deref) was the DirectDraw init
   path. `terranx_PRACX.exe` boots straight to a fully rendered
   1024x768 SMAX main menu, stable (36 % CPU), no fault, no `-2`.
2. Complete `[PRACX]` ini schema (from `prac.dll` strings,
   pracxsettings.cpp): `Disabled, ScreenWidth, ScreenHeight,
   WindowWidth, WindowHeight, ZoomLevels, ScrollMin, ScrollMax,
   ScrollArea, MouseOverTileInfo, ShowUnworkedCityResources,
   ListScrollLines, ZoomedOutShowDetails, MoviePlayerCommand` — plus
   `WindowsFileBox` (v1.01 changelog). `pracx.log` = optional logging
   (`Log=1` did not create it; mechanism unresolved).
3. **prac.dll is NOT loaded** in this configuration (WINEDEBUG=+loaddll
   shows only builtin `DDRAW.dll` native exe); the stability comes from
   the patched exe + ini, not from prac features. Wine loads builtin
   ddraw despite the app-local PRACX `ddraw.dll` (default loadorder);
   `WINEDLLOVERRIDES=ddraw=native,builtin` would be needed to test the
   D3D9 wrapper path.
4. UI automation facts (no WM on :71 → focus is broken,
   `XGetInputFocus` = window 1):
   - Keys via `xdotool key --window 0xa00001 …` (XSendEvent) WORK.
   - XTest clicks (plain `xdotool mousemove X Y; xdotool click 1`) work
     ONLY after `xdotool windowfocus --sync 0xa00001` — always focus first.
   - Game window: `0xa00001 "Sid Meier's Alpha Centauri" 1024x768+0+0`.
   - Main menu → `Escape`+`Return` started a game (Quick-Start-like
     defaults); first-base dialog confirmed with `Return` (base
     "…Prime" founded, Mission Year 2100→2101, Scout Patrol present).
   - Verified click targets (fractions of 1024x768): main menu column
     x≈0.82 (START 0.37 / QUICK 0.46 / SCENARIO 0.56 / LOAD 0.66 /
     MULTI 0.76 / CREDITS 0.86 / EXIT 0.95); in-game MENU (0.07,0.70),
     COMMLINK (0.93,0.70), TURN COMPLETE (0.86,0.76); left command menu
     GAME (0.07,0.438) opens a 12-item dropdown (Simple Menus, 6×
     Preferences, Save Game…Ctrl+S, Load Game…Ctrl+L, Resign, Start New
     Game, Quit).
   - **Dropdown y-estimates from screenshots are unreliable**: a click
     aimed at "Save Game…" (235,576) opened *Preferences…*. `Ctrl+S`
     with the dropdown open is swallowed; `Ctrl+S` in-game opened no
     dialog and wrote no `.sav`. `prac.dll` exports
     `PRACXGetSaveFileName` → when prac features are active the save UI
     may be a Windows common dialog (separate window) — not yet
     observed (prac.dll unloaded). Next session must measure the real
     dropdown geometry from a screenshot before clicking.
5. Save target: none written yet; candidates are game root (classic) or
   `app/saves/` (GOG portable; currently only `auto/`). `game/app/`
   holds only fx/, ico, humanludes.txt, saves/, webcache.zip — the
   install root is the game dir itself.
6. Audio dead (`mmdevapi null` driver) — non-blocking for saves.

### Evidence in the rig

`shots/`: p1 main menu, q3 first-base dialog (in-game), m1/m2 command
menu, g1 GAME dropdown, s2 Preferences dialog (mis-click proof), s3/e1
save attempts, final.png; `state.txt` = window tree + sav search +
x.log tail; `runpracx.sh` = launch + loaddll diagnostics. (Historical note:
that earlier session left processes active; stop only the staged
`/srv/storage/tmp/smac-mint/pfx` prefix with
`WINEPREFIX=/srv/storage/tmp/smac-mint/pfx wineserver -k` rather than broad
`pkill` across unrelated sessions.)

## Next bounded RE slices (`L1-09` follow-up -> `L1-10`)

1. Follow-up `L1-09` notes: mint matching vanilla `terran.exe`/`terranx.exe`
   save pairs and a same-filename no-password hotseat reload control under the
   verified `DirectDraw=0` desktop launch to document post-header chunk framing,
   RNG seed, turn counter, and hotseat curtain field bounds before implementation.
2. `L1-10` reader: implement a bounded C11 save reader covering the documented
   `TERRAN` v86 header and verified record families from synthetic and private
   fixtures.

## Dependencies

OPEN-006, OPEN-017, B-005 (P-37/38/41 per BACKLOG); blocks L2 persistence and
L4 legacy interchange.
