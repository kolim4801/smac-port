# Savegame (.sav) — status: format not yet observable

Provenance/build context: owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest committed as 8e1a4c8).

## Observations (2026-11-17)

- The installation ships **no `.sav` file**: `app/saves/` contains only an
  empty `auto/` directory created at install time. The GOG portable layout
  (`app/`) therefore designates `app/saves/` (auto-save `app/saves/auto/`) as
  the save target; classic installs used the game root.
- Original-format probing requires saves minted by the original executables
  (`terran.exe` 3190840 B, `terranx.exe` 3084288 B present in the tree). No
  Windows/game execution happened in this slice.

## Why this stays open

Layout, versioning, compression/checksums, RNG state, password and probe
state, transient UI state are all unobservable without real saves. The only
community lead (Thinker author: patch-modified saves mostly interoperate,
expanded unit limits change layout) is second-hand and unverified
(research-notes §3). No layout assertion is made here.

## Mint plan (next slice L1-SAV)

1. Run the pristine GOG build under wine + Xvfb on aio-rs (or an owner
   session) — record patch state (PRACX v1.11 present in `__support/app/`;
   base `ddraw.dll` wrapper) in the profile.
2. Mint a fixture set outside git: early/mid/late game, base and expansion,
   hotseat with per-player password, immediately before/after end-turn.
3. Hash fixtures, keep them in private owner storage, document the field map
   and invariants in this file; only hashes/counts/deltas enter the repo.

## Dependencies

OPEN-006, OPEN-017, B-005 (P-37/38/41 per BACKLOG); blocks L2 persistence and
L4 legacy interchange.
