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
| D-012 | Binding legal limits; decoder choice pending | No optional runtime codec libraries bundled; no static LGPL linkage. Font/video/extraction dependency selection remains OPEN-002/009/010. Any candidate needs licence, size and ARM viability evidence here; this log approves no such extra library. Missing media cannot count as complete parity. |
| D-013 | Binding — AGENTS 7–9 / task constraints | One writer/agent per repo. Watchdog slices ≈35 tool calls maximum including checks. Future commits use codex-oauth + gpt-6.1-sol review gate; confirmed FAIL blocks, API outages warn. This bootstrap pass writes only seven Markdown documents and performs no staging/commit or other git writes. |
| D-014 | Design baseline — evidence handling | Do not install unofficial fixes or adopt new AI/balance as reference behavior. Record manual/executable/patch disagreements under OPEN-013. Resolve observable parity against the identified owner build; behavior changes beyond scope need owner decision. |

Dependency proposal template for future entries: exact package/version and purpose;
licence and redistribution obligations; dynamic/static loading; stripped and installed
size on both architectures; transitive dependencies; memory/CPU measurements;
offline availability and missing-library behavior; alternatives; owner approval
where required. No template completion is implied by mentioning a library in a plan.
