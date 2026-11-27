# 1:1 Original Reference Comparison Rig (DECISIONS D-018)

All parity probes, `.sav` fixture generation, and reference screenshots run
**outside git** against the owner's hash-verified GOG Planetary Pack v1.1 tree
(`/srv/storage/games/smac-port/installed`). Generated screenshots stay in
scratch storage (`/srv/storage/tmp/smac-mint/ref-shots/`); verified `.sav`
fixtures stay in `/srv/storage/games/smac-port/fixtures/`, with only SHA-256
checksums committed in [manifests/fixtures-sav.sha256](../manifests/fixtures-sav.sha256).

## 1. Primary Host Rig (`aio-rs` Headless `Xorg :71` + 32-bit Wine)

Staging workdir: `/srv/storage/tmp/smac-mint/` (copies `installed/` into
`game/` so the owner's original install remains untouched).

1. **Display server (`Xorg` dummy driver, 24 bpp, cookie-restricted):**
   - Config `/srv/storage/tmp/smac-mint/xorg-dummy.conf` defines `1024x768` and
     `800x600` modes (`DefaultDepth 24`).
   - Provision a mode-`0600` per-rig authorization file at
     `/srv/storage/tmp/smac-mint/Xauthority` via stdin (for example `xauth`
     `source -` fed from a shell builtin, never passing the cookie in process
     arguments).
   - Start a dedicated `Xorg` display on `:71` with TCP disabled (`-nolisten tcp`),
     bound to that `-auth` file, and logging to `/srv/storage/tmp/smac-mint/xorg.log`.
   - Export matching `DISPLAY` (`:71`) and `XAUTHORITY` environment variables
     for every rig client and never disturb unrelated displays (such as `:99`).
2. **Wine prefix (`win32`) & INI hygiene:**
   - Prefix `/srv/storage/tmp/smac-mint/pfx` (`UseXVidMode=N`, null audio driver).
   - Keep **only** capital-`I` `game/Alpha Centauri.Ini` (CRLF line endings; do
     not leave a conflicting lowercase `.ini` beside it):
     `ForceOldVoxelAlgorithm=1`, `ds3d=0`, `eax=0`, `DirectDraw=0`,
     `DisableOpeningMovie=1`, and `[PRACX] Disabled=0` (`1024x768`).
   - Force Wine's builtin DirectDraw (`WINEDLLOVERRIDES` forcing builtin `ddraw`):
     the GOG folder contains a Windows DDrawCompat `ddraw.dll` that aborts under Wine.
3. **Launching SMAC / SMAX persistently:**
   - Launch from `/srv/storage/tmp/smac-mint/game` under a persistent daemon
     supervisor inside a `1024x768` Wine virtual desktop (`wine explorer /desktop=smac,1024x768`)
     with one of the four verified executables (`terranx_PRACX.exe`,
     `terran_PRACX.exe`, vanilla `terranx.exe`, or vanilla `terran.exe`).
   - Verify the target game executable process itself remains running by its
     own PID rather than relying on `explorer.exe`'s exit code.
   - Terminate only this staged prefix via
     `WINEPREFIX=/srv/storage/tmp/smac-mint/pfx wineserver -k` so unrelated Wine
     sessions stay untouched.
4. **Input & capture discipline:**
   - Before automating input on `:71`, query visible windows and confirm there
     is a single matching window for the launched executable class and
     `"Sid Meier's Alpha Centauri"` title before focusing it and sending events.
   - Always target explicit paths inside `/srv/storage/tmp/smac-mint/ref-shots/`
     when capturing PNG frames with `scrot` so private images never land in the
     repository checkout.
   - `Ctrl+S` opens the in-game `SAVE` dialog; automation enters the save name
     and confirms with `Return` before writing `game/saves/*.SAV` (single-player
     autosaves are written under `saves/auto/`). In `HOTSEAT/EMAIL MULTIPLAYER`,
     confirming that `SAVE` dialog performs Save-and-Exit; reloading a
     passwordless hotseat save re-opens the turn curtain prompt.

## 2. Secondary Comparison Rig (Paired Mac Lima `x86_64` VM)

When an independent x86_64 guest Linux/Wine comparison or fallback is needed:

- Peer access from `aio-rs` uses `aio-remote` against the registered `mac` peer
  over its configured reverse SSH tunnel.
- Configured VM: `isle-x64` (Lima definition `~/isle-vm/isle-x64.yaml`:
  `ubuntu-24.04`, `qemu`, `x86_64`, `4 CPUs`, `4GiB` RAM, `/work` mapped to
  `~/isle-vm/work`).
- Invoke all `limactl` start/shell actions through the `mac` peer remote wrapper
  and pull resulting `.sav` or PNG artifacts back only into private storage
  outside git.

## 3. Clean-Room & Parity Rules

- Treat executables as black-box oracles only (screen pixels, layout metrics,
  font advances, rules/turn outcomes, and `.sav` state deltas).
- Never copy game executables, DLLs, art, sound, `.sav` binaries, or PNG
  screenshots into this repository (enforced by `tools/check-clean.sh`).
