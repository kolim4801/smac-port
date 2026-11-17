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

No `.sav` fixture minted yet: the game now boots and plays headlessly
(see below), but the SAVE GAME dialog interaction is not yet confirmed
(no `.sav` materialised, no dialog window appeared) — one focused UI
session away.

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
x.log tail; `runpracx.sh` = launch + loaddll diagnostics. Game process
was left running; next session should `pkill` + re-launch fresh.

## Mint plan (follow-up slices)

1. L1-SAV-FIX1: re-launch `runpracx.sh xp`, windowfocus, screenshot the
   open GAME dropdown, measure "Save Game…" precisely (or toggle simple
   menus F11 for fewer items), save pre-endturn; TURN COMPLETE; save
   post-endturn; verify `.sav` location; copy to
   `/srv/storage/games/smac-port/fixtures/`, SHA-256 into repo.
2. L1-SAV-FIX2: same flow `runpracx.sh bp` (terran_PRACX.exe, SMAC
   base); also probe whether plain `terran.exe`/`terranx.exe` boot with
   the `DirectDraw=0` ini (would give vanilla-executable fixtures);
   diff SMAC vs SMAX save headers.
3. L1-SAV-FIX3: hotseat via MULTIPLAYER (0.82, 0.76) → hotseat setup,
   2 human players, per-player passwords; mint password/hotseat pair
   fixtures for the field map.
4. Derive the field map clean-room from controlled save pairs (same
   state ± password, ± one turn, ± hotseat player count).

## Dependencies

OPEN-006, OPEN-017, B-005 (P-37/38/41 per BACKLOG); blocks L2 persistence and
L4 legacy interchange.
