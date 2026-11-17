# Rules, faction and UI text formats — first-hand notes

Provenance/build: owner's GOG "Sid Meier's Alpha Centauri Planetary Pack" v1.1
(PRACX + ddraw wrapper edition, English), installed tree
`/srv/storage/games/smac-port/installed` (GOG game id 1207658936, files stamped
2024-11-08), SHA-256 manifest `manifests/gog-1.1-pracx-ddraw-en-installed.sha256`.
Probe method: black-box file inspection only (`file`, `grep`, `head`, `wc`,
2026-11-17). No game executable was run, no decompiler output used. Byte dumps
stay out of the repository; only structural facts are recorded here.

## File inventory and observed roles

| File(s) | Role (observed) |
|---|---|
| `alpha.txt` (1135 lines) | Base-game rules + content database |
| `alphax.txt` (1269 lines) | Expansion superset of the same database |
| `angels.txt`, `cyborg.txt`, `pirates.txt`, `drone.txt`, `caretake.txt`, `usurper.txt`, `fungboy.txt` | One expansion faction each; single `#<NAME>` section |
| `sid.txt` | Faction **template** (self-labelled "FACTION FILE: TEMPLATE", section `#SID`); documents the record grammar in its comment header |
| `brian.txt` (section `#BRIAN`) | Shipped dev/test faction — usage unverified |
| `jackal.txt` | Starts with UI-script directives (`#FILEWIN_LOAD`), not a faction record — role unclear, verify in census |
| `Script.txt` (10873 lines), `xscript.txt`, `alienIscript.txt`, `alienuscript.txt` | UI/menu/dialog layout scripts (base, expansion, and alien/expansion variants) |
| `help.txt`/`helpx.txt`, `concepts.txt`/`conceptsx.txt`, `tutor.txt`, `Blurbs.txt`/`blurbsx.txt`, `TECHSHORTS.txt`, `interlude.txt`/`interludea.txt`/`interludex.txt`, `holobook.txt`, `monument.txt`, `flavor.txt` (`#INFANTRY` …), `menu.txt`, `facedit.txt`, `system.txt`, `planets.txt`, `basename.txt` (`#INVERTLIST` …) | Narrative/help/label databases keyed by the same section grammar |
| `movlist.txt` (`#PROJECTS` …), `SCENARIO.txt`, `app/humanludes.txt` | Movie lookup table; scenario authoring doc; GOG-app text |
| `readme.txt`, `readme_ac.txt`, `SMAC_XP2000_readme.txt` | Build/patch documentation (facts only; prose not copied) |

## Container/layout facts

- Plain text; `#SECTION` headers at column 0; records are comma-separated and may
  span multiple indented continuation lines.
- `;` introduces full-line comments (files open with Firaxis copyright comments);
  alpha.txt contains a `##`-prefixed translator note block (including a fully
  commented sample faction record) that a parser must skip, and ends with the
  marker line `# ; This line must remain at end of file` — tolerate, do not
  interpret.
- alpha.txt section order (observed, complete): RULES, TERRAIN, RESOURCEINFO,
  WORLDBUILDER, WORLDSIZE, TIMECONTROLS, TECHNOLOGY, CHASSIS, REACTORS, WEAPONS,
  DEFENSES, ABILITIES, MORALE, DEFENSEMODES, OFFENSEMODES, UNITS, FACILITIES,
  ORDERS, COMPASS, PLANS, TRIAD, RESOURCES, ENERGY, CITIZENS, SOCIO, SOCECONOMY,
  SOCEFFIC, SOCSUPPORT, SOCTALENT, SOCMORALE, SOCPOLICE, SOCGROWTH, SOCPLANET,
  SOCPROBE, SOCINDUSTRY, SOCRESEARCH, DIFF, BONUSNAMES, FACTIONS, MANDATE, MOOD,
  REPUTE, MIGHT, PROPOSALS, NATURAL.
- alphax.txt contains the same section list **plus** `#NEWFACTIONS` and
  `#CUSTOMFACTIONS` (expansion-only sections; the expansion faction files above
  are the per-faction counterparts referenced from there — exact linkage pending
  census).
- Faction record grammar (from the sid.txt template comments and the Data Angels
  file): formal name, short epithet, plural noun, leader gender (F/M), number
  marker, leader name, leader gender, then **five integer AI weights** (template
  comments name them ai-fight, ai-power, ai-tech, ai-wealth, ai-growth), then a
  modifier list (kind+value pairs; kinds observed: TECH, SOCIAL, PSI, PROBECOST,
  FREEFAC, TECHSHARE, UNIT), then preferred-social rows (Politics, Values),
  adjective/noun forms, leader surname + first base name, title and adjective
  lists, and dialogue template lines using bracketed `[...]` substitution
  markers. Exact per-field arity and enumeration domains need a per-record
  census (OPEN-004).
- UI scripts: flat sequence of `#name` element definitions with single-flag
  directives such as `#xs`, `#caption`, `#itemlist`, `#button`, `#x`, `#y`.
  Declarative layout only; no loops/conditionals observed. This is **not** a
  general-purpose scripting language (MASTER-PLAN §6.4 assumption holds).

## Encoding

All probed files are 7-bit ASCII with CRLF terminators; zero high-byte lines in
every sampled file (English edition). Localized editions unprobed.

## Endianness

Not applicable (text).

## Bounds/invariants for the future reader

- Preserve section order and record identifiers; unknown sections/fields must
  fail with filename/section/line diagnostics, never silently drop.
- Bracketed substitution markers and `$DATE4`-style tokens (scenario.txt) are
  part of the string sub-language; both must round-trip.
- No numeric bounds asserted yet — per-section field counts pending (L1-CEN).

## Unknowns

Per-section field semantics/arity; hardcoded vs data-driven behaviour split;
precedence of scenario-bundled overrides (shipped scenario "2Build" carries its
own `alpha.txt`, Borehole carries `ter1.pcx`); roles of `jackal.txt`/`brian.txt`;
localization encodings. Tracked as OPEN-004 / B-004.

## Dependencies

B-004 (P-06/14/35/38 per BACKLOG), OPEN-004; blocks the L1 text reader slices
and the L3 rules engine.
