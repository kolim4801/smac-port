# Architecture proposal

Status as of 2026-11-27. `core`, `platform`, `render`, and `input` have L0
foundations implemented (`edb99e7`..`d42581f`). `vfs`, `fmt`, `rules`, `sim`,
`ui`, and `audio` remain L1+ stubs. Scope, evidence, budgets and OPEN/OWN
definitions are authoritative in
[MASTER-PLAN](docs/plan/MASTER-PLAN.md). Decisions are in [DECISIONS](DECISIONS.md).

## Module map

| C11 directory | Owns | Must not own |
|---|---|---|
| `src/core` | IDs, bounded allocation/containers, arithmetic, RNG, canonical byte encoding, hashing and diagnostics | SDL objects or game content |
| `src/platform` | SDL2/window lifecycle, filesystem/clock adapters, device discovery and Linux input identity | Game-rule decisions |
| `src/render` | Logical viewport, clipping, palette/glyph/image caches, draw ordering and backend submission | Visibility decisions based on unrestricted state |
| `src/fmt` | Checked text/binary decoders, documented legacy import/export, native save encoding | Gameplay mutations or original binary calls |
| `src/sim` | Authoritative world, faction/base/unit state, turn phases, AI and event generation | Wall-clock dependence or direct filesystem/UI access |
| `src/rules` | Runtime source-data interpretation, immutable catalogues, semantic evaluators | Hardcoded replacement faction/tech datasets |
| `src/ui` | Screen state, perspective-filtered view models, action menus and focus | Unvalidated mutation of sim state |
| `src/input` | Device registration/authority, epoch filtering, gesture/pad/key mappings | Separate game rules for each input mode |
| `src/vfs` | Verified data roots, contained paths, original overlay semantics, private cache/output roots | Modification of the source installation |
| `src/audio` | Bounded mixer, speech/effects, music scheduling and movie audio | Consumption of simulation RNG |

Dependency direction: core is independent; platform and VFS supply services to
loaders; fmt produces validated records/resources; rules exposes immutable data
and pure calculations; sim consumes those and validated commands; UI consumes
filtered views. Render/audio consume presentation requests. The executable's
composition root wires these layers. No dependency from sim/rules back to UI,
SDL2, renderer, decoder callbacks or operating-system time. No network module.

## Data flow

```mermaid
flowchart TD
    O[Owner's read-only GOG copy] --> H[Manifest verification]
    H --> V[VFS and bounded readers]
    V --> R[Immutable rules and resource catalogues]
    V --> L[Legacy or native save decoder]
    L --> S[Authoritative simulation state]
    D[Registered physical devices] --> A[Active seat and epoch filter]
    A --> U[UI actions and focus]
    U --> C[Ordered validated commands]
    R --> S
    C --> S
    S --> P[Perspective-filtered views and events]
    P --> U
    P --> G[Backend-neutral draw list]
    P --> M[Audio and movie presentation]
    G --> E[SDL2 GLES2]
    G --> W[SDL2 software]
    S --> F[Canonical save and replay hash]
```

Resource loading is explicit and checked before a transition needs the resource.
Simulation references stable integer IDs; live pointers, SDL handles and file
positions are never serialized. Bounds and aggregate allocation limits apply even
to owner files. Unknown variants produce actionable errors, not guessed layouts.

Rules and resource profiles identify base/expansion, installed build, language,
scenario overrides and user modifications. Two different rule sets cannot share a
replay identity merely because their filenames match. Cache keys include source
hash and decoder/schema version. User changes create a distinct profile without
altering the preserved source installation.

## Determinism and turn scheduling

Define a transition as **(saved state, ordered inputs) → (next state, events)**.
Saved state includes a content/rules fingerprint that resolves to an immutable,
verified runtime catalogue. Loading fails clearly when that profile is unavailable.

State includes all information affecting future decisions: active faction and
phase, calendar, world/base/unit state, diplomacy/council queues, visibility,
native activity, AI continuation state, pending orders and all simulation RNG
streams. Use a specified seedable PRNG and persist its complete state and algorithm
version. Original RNG compatibility is investigated independently (OPEN-006/013).

Use fixed-width integers, explicit signedness/overflow rules, deterministic division
and rounding, stable entity traversal and tie-breaking. Never serialize raw C
structs or hash padding. Seeded AI uses deterministic work counts; it cannot make
fewer decisions on slow hardware. Rendering may yield between deterministic work
chunks, but no frame time alters order or results. Sound/music randomness belongs
to a separate presentation stream.

Validate commands against faction ownership, phase and rules. UI previews use the
same pure rule queries as execution. Illegal commands leave state unchanged and
produce a diagnosable result. AI issues equivalent validated actions. Debug replay
logs use semantic actions and schema versions, not SDL event recordings.

Verification: replay after every checkpoint and across save/reload, gcc/clang,
x86_64/ARM64, GLES2/software and different presentation rates. Compare canonical
state hashes per command/phase, with field-level diagnostics on mismatch. Native
determinism does not by itself prove behavioral equality with the original game.
That requires owner-build differential probes from the master inventory.

## Render and media paths

Use one draw-list contract for tiles, images, glyphs, clipping and ordered layers.
On ARM request SDL2 `opengles2`, inspect the actual renderer, and explicitly fall
back to `software` if initialization fails. SDL documents both backends; the
availability of either on the target image still needs testing.
[SDL2 renderer documentation](https://wiki.libsdl.org/SDL2/SDL_HINT_RENDER_DRIVER).

Logical UI coordinates support scalable hit targets while preserving original
information. Palette expansion, transparent indices, unit-part ordering and glyph
metrics follow format notes. CVR rendering may use CPU-generated cached views;
that representation is provisional until OPEN-007 resolves composition and memory
cost. Software output must preserve features, not replace units with placeholders.
Cache eviction and resolution changes affect presentation only.

Movies and speech consume queued presentation events. Skipping a movie or disabling
an animation must not change the completed simulation outcome. Audio callbacks
consume prepared buffers without blocking, allocating or mutating simulation.
Dynamic music is a format/scheduler task, not permission to ship substitute tracks.
WVE is publicly identified as EA TQI/ADPCM; owner probing and decoder selection
remain open. [Format survey](docs/formats/research-notes.md#3-community-format-knowledge-inventory).

SDL2 is the approved runtime dependency. Font, codec and extraction libraries are
**candidates only**: record licence, installed/linked size, ARM availability and
distribution effects before adoption. Optional runtime codec libraries must not be
bundled or statically LGPL-linked, per LEGAL §6. Full media playback remains a
release requirement, even if a development configuration can report it unavailable.

## Input authority and hotseat

A physical device/seat has an explicit registered identity and owner. Mouse plus
keyboard can form a single adopted seat; touch or a controller is another possible
adopted device. Only the active human's adopted source reaches UI/action dispatch.
The event envelope carries device identity and a turn-ownership epoch. Filter
stale or inactive events before focus, camera, text entry or gameplay is touched.

Handover neutralizes the previous perspective, stops its speech, clears input state
and increments the epoch. A registered incoming source confirms the curtain before
its private view appears. One shared device may serve successive humans. A player
cannot seize authority mid-turn merely by moving another device. Save/restore and
disconnect recovery use the same ownership state machine. Deferred human diplomacy
is processed on the recipient's turn, not with an inactive controller.

SDL2 keyboard events do not distinguish physical keyboards; enforceable multi-seat
keyboard/mouse routing therefore needs an investigated Linux backend or explicit
shared-seat limitation. [SDL2 keyboard-event API](https://wiki.libsdl.org/SDL2/SDL_KeyboardEvent).
OPEN-014 is a correctness gate. OS lifecycle events remain separate. No network
authentication, split-screen rendering or remote player service is introduced.

## Save and interchange strategy

Two layers are required; they must not be conflated:

1. **Native canonical persistence:** versioned, length-delimited sections with
   explicit little-endian scalar encoding, stable IDs, validation bounds and an
   integrity checksum. Include rules/data identity, RNG, phase, ordered pending
   work and local hotseat state. Native saves support manual/automatic saving and
   deterministic replay; an internal representation is not a new gameplay feature.
2. **Original-format interoperability:** independent readers and writers based on
   approved notes for owner saves, maps and scenarios. Identify exact supported
   versions and test original → native → original round trips on the reference
   executable. Original-format editor output remains in scope. Native-only saves
   are not sufficient evidence for P-41 completion.

Do not promise a particular original field layout or compression scheme before
OWN-1/OPEN-005/006/017. Map native concepts to observed legacy state explicitly;
retain unknown fields only when provenance and invariants make doing so safe. A
lossy export must fail with a precise reason, never drop factions, queued diplomacy
or rule state silently. Port-specific physical-device bindings live in native/local
metadata, not invented bytes in original saves. Native import must handle original
games with more humans than the authorized six via a clear unsupported-mode error,
not silently convert a player to AI.

Stage validated writes in the destination user-data filesystem, flush and replace
atomically; failed writes leave the previous save usable. Truncation, invalid IDs,
oversized lengths, unavailable data profiles and incompatible versions fail before
state activation. Unknown native versions are rejected unless a tested migration
exists. Rebind physical devices on load and show the neutral curtain before any
private hotseat view. Never write game content or owner saves into the repository.

## Resource and acceptance boundaries

Use small transient arenas, bounded texture/sample caches and lazy decoding; avoid
duplicating full game resources for each human. Record aggregate peak allocations,
RSS and GPU memory, plus cold-load/round/frame latency. Exact limits and workload
definitions are in [MASTER-PLAN §7](docs/plan/MASTER-PLAN.md#7-vim1s-budgets--acceptance-criteria).
The software path, real ARM hardware and six-player isolation are gates, not optional
post-release work. No measured result exists at this planning baseline.
