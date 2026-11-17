# Savegame (.sav) — status: format not yet observable; mint rig mostly solved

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

## Why this stays open

No `.sav` fixture could be minted this slice: every rendering-capable
configuration (24 bpp + GLX) still trips the game's own 800x600x8
mode-set requirement, and PRACX (which removes the crash) exits on the
same failed mode set unless configured to run windowed/at-current-mode.
Layout, versioning, compression/checksums, RNG state, password and probe
state therefore remain unobservable. The only community lead (Thinker
author: patch-modified saves mostly interoperate, expanded unit limits
change layout) is second-hand and unverified (research-notes §3).

## Mint plan (follow-up slice L1-SAV-WINE)

1. Configure PRACX for windowed/current-resolution operation (probe
   `Alpha Centauri.ini` PRACX keys; candidates from binary strings +
   changelog: `MoviePlayerCommand`, `Disabled`, `ResolutionScale`,
   windowed via ALT+ENTER default), launch `terranx_PRACX.exe` under the
   existing Xorg-dummy rig (`/srv/storage/tmp/smac-mint/`, scripts
   `boot.sh`/`act.sh` are keep-alive + input/screenshot helpers).
   Fallback candidates: `terranx_mod.exe`-style loaders, or a DDraw
   wrapper that reports 8 bpp success at 24 bpp (e.g. DDrawCompat-style
   native ddraw.dll via WINEDLLOVERRIDES=ddraw=native).
2. Drive UI headlessly (xdotool + scrot, vision-assisted): Quick Start →
   save (pre-endturn) → end turn → save (post-endturn) for both exes;
   then hotseat setup with per-player passwords.
3. Mint early/mid/late fixtures (mid/late via scripted long-play or
   owner session), hash them, keep them in
   `/srv/storage/games/smac-port/fixtures/` (private owner storage,
   outside the repo); only hashes/counts/deltas enter the repo.
4. Derive the field map clean-room from controlled save pairs (same
   state ± password, ± one turn, ± hotseat player count).

## Dependencies

OPEN-006, OPEN-017, B-005 (P-37/38/41 per BACKLOG); blocks L2 persistence and
L4 legacy interchange.
