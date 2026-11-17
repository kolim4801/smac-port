# smac-port — Agent Rules (binding)

Clean-room native port of **Sid Meier's Alpha Centauri** (1999, Firaxis Games) including
the **Alien Crossfire** expansion (owner's GOG copy) to Linux x86_64/ARM64. Minimum
hardware target: Khadas VIM1S. Family sibling of `swat3-port` / `isleforge` / `realmrun`
— follow their conventions.

## Non-negotiable rules

1. **Clean-room discipline:** never copy, paste, commit or link original code or
   decompiler output. Disassembly/RE work happens for *notes only* (`docs/formats/*.md`).
   No game assets in the repo, ever. The parity source of truth is the owner's GOG copy
   + the feature inventory in `docs/plan/MASTER-PLAN.md` §1.
2. **Full feature parity required — base game AND Alien Crossfire.** Nothing SMAC/X can
   do may be missing. The ONLY additions allowed (owner-approved 2026-11-17, DECISIONS
   D-003) are:
   - (a) **full touch support** — the entire game is playable touch-first (map, base
     screen, social engineering, diplomacy, menus, combat), not menu-only;
   - (b) **controller support** — all screens reachable, faction/turn flow pad-only
     possible;
   - (c) mouse+keyboard stays the reference input (native parity).
   Everything else needs explicit owner approval first (DECISIONS entry before work).
3. **Hotseat multiplayer up to 6 human players** (owner-approved): all players share one
   screen. During a player's turn ONLY that player's currently adopted input device is
   authoritative; all other players' devices are ignored until the turn passes. No split
   screen, no online play, no networking stack.
4. **Language & deps:** C11 only (no C++ core), SDL2, CMake + Ninja, clang/gcc.
   **No Python** anywhere (family rule). New dependencies need a written size/licence
   justification in DECISIONS.md.
5. **VIM1S budgets are acceptance criteria** (MASTER-PLAN §7): measure before merging
   perf-relevant work; cgroup-limited ARM64 proxy first, real VIM1S confirmation at the
   gate. Never regress a budget without an owner-approved decision entry.
6. **Deterministic rules engine:** turn resolution is a pure, replay-verifiable function
   of (saved-game state, ordered inputs); combat RNG must be seedable. Data (faction
   scripts, tech tree) is loaded from the owner's copy — never hardcoded forks of it.
7. **Pre-commit gate:** before every `git commit`, let the hook review the staged diff —
   strictly **codex-oauth + gpt-6.1-sol** (hook Regelstand a3/a4; DeepSeek retired
   2026-11-17). Only a confirmed `VERDICT: FAIL` blocks; API/network outages warn but do
   not block. Bypass only consciously via `SKIP_REVIEW_GATE=1`.
8. **One repo = one agent.** No concurrent writers. Watchdog workers: stay within the
   tool-call/time caps, keep `check-clean` green, follow the slice in CHECKLIST.md.
9. **Never build in `/tmp`** (7.9 GB tmpfs): use `build/` in-repo or `/srv/storage/tmp`.

## Repo map

- `docs/plan/MASTER-PLAN.md` — the plan (inventory, RE methodology, architecture, input
  workstreams, hotseat workstream, audio/video strategy, VIM1S budgets, roadmap
  L0..L5, risks).
- `docs/formats/` — clean-room RE notes per file format (notes only, no decomp code).
- `manifests/` — SHA-256 manifests for the owner's GOG edition (installer + installed
  tree, family style). `tools/` — C11 format dumpers and installer helpers.
- Checklists live in the organizer watchdog (`organizer/watchdog/checklists/smac-port.md`);
  `CHECKLIST.md` here is a live symlink, not committed.
