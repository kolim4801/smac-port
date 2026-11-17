# Community RE survey — SMAC / Alien Crossfire

Survey date: **2026-11-17**. Bootstrap FMT-0. Public facts, source locations and
licence observations only; no implementation, game data, binary excerpts or
decompiler output. Prepared under [LEGAL §4](../../LEGAL.md). This is a web survey,
not an examination of the owner's installation.

Evidence labels: **P** = publisher/developer documentation, including identified
mirrors; **A** = project author or tool author's account; **C** = community report;
**I** = search-index text where direct retrieval failed. A public description does
not establish compatibility with a particular GOG installer. OPEN-* and OWN-* are
defined in [MASTER-PLAN §9](../plan/MASTER-PLAN.md#9-risks-and-open-questions).
All links below were searched or opened during this survey. No code repositories
were cloned and no implementation/source files were inspected.

## 1. Rights, edition and reference build

**Electronic Arts** is the current publicly identified publisher/rightsholder for
the combined product. GOG identifies Firaxis as developer and carries an EA
copyright notice; EA's Steam listing also publishes both games together. These
establish the public attribution, not a complete chain of title for every asset
or licensed mark (OPEN-001). Firaxis's development credit does not establish that
2K owns this game's publishing rights. [S01, S02]

GOG's exact advertised product is **Sid Meier's Alpha Centauri Planetary Pack**:
the base game plus **Alien Crossfire**. Its goodies list is **manual, reference
card, avatars**. The retrieved listing advertises Windows and English text/audio;
an offline installer is available without Galaxy. The 2024-11-13 changelog says
an additional PRACX executable was added. It also mentions cloud saves. [S01]

**OWN-1 / OPEN-002:** installer version, executable hashes, official patch levels,
optional launcher contents, manual filenames, included scenarios, and exact asset
counts remain unverified. Store metadata cannot certify the owner's installed
tree. Do not describe PRACX, Scient or a balance mod as the baseline merely because
it can be installed alongside the game. Cloud integration is a storefront feature,
not a requirement for this offline engine.

| ID | Source and evidence | Licence observation |
|---|---|---|
| S01 | P — [GOG product, goodies and changelog](https://www.gog.com/en/game/sid_meiers_alpha_centauri?countryCode=GM&currencyCode=USD) | Commercial game and store text; no open-content grant established |
| S02 | P — [EA's Steam product listing](https://store.steampowered.com/app/2204130/Sid_Meiers_Alpha_Centauri_Planetary_Pack/) | Commercial product; no redistribution permission inferred |

## 2. Ecosystem and prior work

| Project/community | Survey finding | Source / licence |
|---|---|---|
| Scient's unofficial patch | Fixes for SMAC and SMAX; author-maintained release notes include font installation and replacement-font changes. Patched binaries are not a native replacement engine. | A — [project README](https://github.com/DrazharLn/scient-unofficial-smacx-patch/blob/master/readme.md). No blanket licence for original game material established. |
| Yitzi's patch | SMAX executable patch expands configurable rules and changes/fixes behavior. The author's explanation emphasizes exposing additional variables in `alphax.txt`. | A — [author statement reproduced by Apolyton](https://apolyton.net/articles/civilization-news/smac/9313274-yitzi-s-unofficial-smax-patch-up-to-v-2-5b-and-counting/page2); [AC2 patch catalog](https://alphacentauri2.info/index_action-downloads-cat-2.html) lists 3.5d. Redistribution terms unverified. |
| PRACX | Windows renderer/UI patch: resolution/window handling, scrolling, zoom and overlays; requires the original engine. | A — [README](https://github.com/DrazharLn/pracx); [licence](https://raw.githubusercontent.com/DrazharLn/pracx/master/LICENSE.txt) explicitly CC0. This does not license game content. |
| Thinker | C++ DLL extension to SMAX with rewritten production/movement AI, automation and other changes; includes Scient fixes. | A — [README](https://github.com/induktio/thinker); [MIT licence](https://raw.githubusercontent.com/induktio/thinker/master/License.md). Its AI/balance is not original-game evidence. |
| SMACX AI Growth | Author's data rebalance covering factions, techs, social models, map generation and AI inputs. | A — [CivFanatics release description](https://forums.civfanatics.com/resources/smacx-ai-growth-mod.31053/); author states CC-BY-NC, version unspecified on page. |
| Other patch/mod families | Community index lists Kyrub, Dio, SMAC-in-SMAX and The Will to Power. Current maintenance and detailed compatibility not verified. | C — [GOG community patch index](https://www.gog.com/forum/sid_meier_s_alpha_centauri_/unofficial_patches/post3); per-project licences OPEN-003. |
| Adamite | Public patch-tool repository linked by users reporting SMAX compatibility fixes. Scope needs author-release verification before relying on it. | A/C — [repository metadata](https://github.com/nathan-baggs/Adamite), BSL-1.0 badge; [reported use](https://www.gog.com/forum/sid_meier_s_alpha_centauri_/windows_11_24h2_crash/page5). No code examined. |
| Alpha Centauri 2 | Patch, faction, graphics, scenario and modding archive. Some pages returned HTTP 403; indexed copies remain discoverable. | C/I — [modding survey](https://alphacentauri2.info/wiki/Modding.html), [site](https://www.alphacentauri2.info/). Site-wide licence not verified. |
| Apolyton | Historical AC Creation and multiplayer/modding discussions. | A/C — [AC Creation](https://apolyton.net/forum/other-games/alpha-centauri/ac-creation), [FAQ](https://apolyton.net/forum/other-games/alpha-centauri/232962-smacx-faq-commonly-asked-questions-and-answers). Individual posts/downloads retain their own terms. |
| CivFanatics / ModDB | Catalogs contain maps, factions, terrain/UI modifications and scenarios. Catalog availability is not a licence to redistribute them. | A/C — [CivFanatics downloads](https://forums.civfanatics.com/resources/categories/alpha-centauri-downloads.111/), [ModDB addons](https://www.moddb.com/games/alpha-centauri/addons). Per-item licences. |

### Prior ports, clones and RE attempts

* **Loki's commercial Linux port existed**, including expansion content. The
  archived product page and later installation notes establish prior native Linux
  work. It is not an open-source engine release. [Loki product archive](https://www.lokigames.com/products/smac/index.php3f),
  [maintenance instructions](https://github.com/DrazharLn/smac-loki-linux) (P/A;
  proprietary game; instruction licence unverified).
* **GLSMAC exists:** an OpenGL/SDL2 reimplementation requiring original resources.
  Its README describes incomplete gameplay and differences in AI, map generation
  and networking. The repository identifies AGPL-3.0. No claim of complete parity
  follows from its existence. [Author README and metadata](https://github.com/afwbkbc/glsmac)
  (A). Neither code nor scripts were inspected or imported.
* **opensmac and JAC** are historical clone efforts described by the AC2 modding
  survey: a Python/pygame project and a Java project respectively. That account is
  historical, not proof of present maintenance; current authoritative repository
  locations/licences remain OPEN-003. Mentioning their languages does not authorize
  them in this C11 repository. [AC2 survey](https://alphacentauri2.info/wiki/Modding.html)
  (C/I, direct request returned 403).
* **RE/decompilation work exists:** the same community survey reports Scient's
  earlier effort toward a compilable reconstruction and an unpublished database.
  A separate public **smac-re** repository advertises rule/formula and format
  research, address registries and a Wine/debugger harness. Only project-level
  metadata was consulted; its artifacts and provenance are not adopted here.
  [Project description](https://github.com/hirusheth/smac-re) (A; licence unverified).

**Negative findings, bounded to this search:** no complete, independently validated,
clean-room C11 engine covering both games and ARM64 was identified. No complete
public byte-level specification for all original saves/scenarios or the dynamic
music system was established. No official release of the original game's source
was identified. These are search outcomes, not claims that such work cannot exist.
Searches included “Alpha Centauri open source remake”, “opensmac github”, “Alpha
Centauri decompilation”, “Alpha Centauri savegame format”, “Alpha Centauri map
format”, and codec/font-specific queries. In particular, “no prior port exists”
would be false.

## 3. Community format knowledge inventory

These are leads with differing confidence, **not binary-layout specifications**.
All owner-file verification is blocked by OWN-1. No offsets, magic values, struct
layouts or decompression algorithms are asserted in this bootstrap pass.

| Surface | Publicly supported knowledge | Evidence / unresolved work |
|---|---|---|
| Rules text | `alpha.txt`, expansion `alphax.txt`, and faction text files expose game parameters. Editing guides discuss sectioned records, identifiers and cross-references. | [Official manual, Appendix 4](https://manuals.plus/m/840be5ea5f1b5ddc6d3f291e8668fbb2208dc40f50e3b8c38d8c6f73592ef265.pdf) (P, mirror); [community alpha(x) guide](https://alphacentauri2.info/wiki/Alpha%28x%29.txt_editing.html) (C/I). Encoding, grammar, precedence, hardcoded exceptions: OPEN-004. |
| Factions and text/UI | Faction descriptions/bonuses and diplomatic text are editable; manual identifies `script.txt`. Community guide documents faction keys. | [Faction editing guide](https://alphacentauri2.info/wiki/Faction.txt_editing_guide.html) (C/I). Help, tutorial, label and expansion counterpart file inventory, substitutions and layout rules: OPEN-004/009. |
| Maps and scenarios | Built-in map/scenario editors are documented; scenario downloads combine maps, custom factions and rule changes. | Base manual Appendix 4; [AC2 modding survey](https://alphacentauri2.info/wiki/Modding.html). Exact extensions, map topology, scenario bundles, embedded state, events/objectives and round-trip behavior: OPEN-005. No complete specification verified. |
| Savegames | Manual identifies `.sav`. Thinker's author documents qualified compatibility with original saves, with an exception for expanded unit limits. | [Thinker Details](https://github.com/induktio/thinker/blob/master/Details.md) (A). This is not a disk-layout specification. Versions, compression/checksums, RNG, passwords and transient state: OPEN-006. |
| 2D art | Community editing knowledge identifies PCX sprite sheets for terrain, native life and UI. Palette/transparent-index behavior needs independent verification. | [AC2 modding survey](https://alphacentauri2.info/wiki/Modding.html) (C/I); [author terrain/UI mod listings](https://forums.civfanatics.com/resources/categories/alpha-centauri-downloads.111/). OPEN-007. |
| Units / Caviar | Ford_Prefect's `.cvr` editor can recolor unit parts and export descriptive text. The author's interview explicitly reports incomplete colors/normals knowledge; it is not a complete modeling specification. | [Author interview](https://www.alphacentauri2.info/) and [author announcement](https://www.gog.com/forum/sid_meier_s_alpha_centauri_/new_tool_for_modding_units) (A). CVRPlay is also named in [community toolkit inventory](https://apolyton.net/forum/other-games/alpha-centauri/ac-creation/173392-c4-ac-all-unofficial-toolkit). Tool licences unverified. OPEN-007. |
| Sound effects / speech | Firaxis's historical FAQ identifies WAV as an editable format. SMAX sound-repair release notes identify WAV files under FX. | [Firaxis FAQ mirror](https://datapacrat.com/Art/FIRAXIS/SITE/FAQ.HTM) (P; prerelease), [sound-repair author listing](https://alphacentauri2.info/index_action-downloads-sa-view-down-128.html) (A/I). Sample encodings, rates, loops, speech triggers: OPEN-008. |
| Dynamic music | Community documentation identifies faction-related `.amb` files and describes differences in expansion music selection. It does not supply a complete verified parser/scheduler specification. | [Apolyton FAQ](https://apolyton.net/forum/other-games/alpha-centauri/232962-smacx-faq-commonly-asked-questions-and-answers) (C). Event sequencing, sample bank references, transitions and RNG: OPEN-008. Do not treat it as merely a playlist of full songs. |
| Movies | MultimediaWiki's RE catalog identifies SMAC `.wve` as **EA TQI video** with **EA ADPCM audio**, in the EA chunked multimedia family; its table marks little-endian. This is not evidence for Smacker/Bink. | [Electronic Arts Formats](https://wiki.multimedia.cx/index.php?title=Electronic_Arts_Formats) (format-research documentation). Owner's base/expansion file headers and all codec variants: OPEN-010. No game movie was downloaded. |
| Fonts / UI assets | Scient release notes mention registering an Alpha Centauri font and changing Arial files. This establishes a font dependency, not permission to redistribute Windows fonts. | [Scient README](https://github.com/DrazharLn/scient-unofficial-smacx-patch/blob/master/readme.md) (A). Actual font containers, metrics, fallback mapping, encoding, sprite/font interactions: OPEN-009. |

The original manual and official-site mirrors are proprietary publications, not
openly licensed source material. Community editing guides may reproduce game text;
only factual observations are used here. MultimediaWiki and AC2 page licences were
not established in this pass: no text or tables are copied. Accessible source code
or a permissive tool licence never overrides this repository's facts-only rule.

## 4. Original multiplayer — historical facts, separate from port scope

The historical Firaxis FAQ describes up to **seven LAN players**, Internet play,
and two-player modem/serial connections; it discusses simultaneous movement and
turn timers. Because this is prerelease material, it is not sufficient to freeze
the final connection menu. [Firaxis FAQ](https://datapacrat.com/Art/FIRAXIS/SITE/FAQ.HTM)
(P, mirror). The shipped installation guide names **TCP/IP** and **IPX** connection
paths and an overall **two-to-seven-player** range. [Install-guide mirror](https://www.scribd.com/document/285172481/Sid-Meier-s-Alpha-Centauri-Manual)
(P, retrieved text). Per-transport caps and shipped timer options: OPEN-011.

The original **v2.0 update added hotseat and PBEM**. Its release notes describe
choosing human factions, optional passwords on each player's first turn, and a
next-player prompt after ending a turn. PBEM uses Save and Exit at that prompt,
then an externally transferred save. Human diplomacy can span successive turns:
the recipient sees a proposal when their turn begins. [Original patch notes mirror](https://www.mobygames.com/game/4/sid-meiers-alpha-centauri/patches/)
(P). The expansion manual confirms hotseat/PBEM among incorporated enhancements.
[Expansion manual](https://oldgamesdownload.com/manual/sid-meier-s-alien-crossfire-linux-manual-english/)
(P, mirror).

**Cap distinction:** seven faction/player slots in historical material must not be
confused with fourteen selectable factions across both games. This survey has not
independently verified seven-human hotseat operation on the GOG build. OPEN-011
retains that test. The port's **six-human** cap and device-exclusive handover are
owner requirements, not claims about the original. Network protocols, remote
simultaneous play, modem/serial, network chat/voice and PBEM transfer are outside
the expressly authorized local-only scope; see D-004.

## 5. Gameplay evidence index for the parity inventory

The [master inventory](../plan/MASTER-PLAN.md#1-feature-inventory--parity-source-of-truth)
uses the source IDs below. Each source supports the indicated domain; none supplies
an independently checked, complete catalogue of the owner's build. Names here are
compatibility identifiers, not copied rules tables or narrative text.

| ID | Domain / source | Evidence and licence |
|---|---|---|
| G01 | [Base manual](https://manuals.plus/m/840be5ea5f1b5ddc6d3f291e8668fbb2208dc40f50e3b8c38d8c6f73592ef265.pdf): menus, screen families, editors, preferences | P, proprietary manual mirror; page numbering varies by edition |
| G02 | [Expansion manual](https://oldgamesdownload.com/manual/sid-meier-s-alien-crossfire-linux-manual-english/): expansion systems, components, facilities and techs | P, proprietary manual mirror; Linux edition, verify Windows differences |
| G03 | [Faction index](https://alphacentauri2.info/wiki/Faction_index.html) | C, retrieved with site warnings; no blanket licence verified |
| G04 | [Social engineering](https://alphacentauri2.info/wiki/Social_Engineering.html) | C/I, direct 403; names/behavior need OWN-1 confirmation |
| G05 | [Research](https://alphacentauri2.info/wiki/RESEARCH.html), [Faction economy](https://alphacentauri2.info/wiki/Faction_Economy.html) | C/I, no blanket licence verified |
| G06 | [Base systems](https://alphacentauri2.info/wiki/Base.html), [Drones](https://alphacentauri2.info/wiki/Drones_%28Basic%29.html) | C/I, no blanket licence verified |
| G07 | [Terraforming inventory](https://alphacentauri2.info/wiki/Category-Terraforming.html), [Landmarks](https://alphacentauri2.info/wiki/Landmarks.html) | C/I, no blanket licence verified |
| G08 | [Firaxis strategy notes mirror](https://alphacentauri2.info/official/SidMeier-sAlphaCentauriStrategy_cfm.html), [special abilities](https://strategywiki.org/wiki/Sid_Meier%27s_Alpha_Centauri/Special_Ability) | P/I and C; mirror proprietary, wiki licence revision unverified |
| G09 | [Diplomacy](https://alphacentauri2.info/wiki/Diplomacy.html), [Economic victory](https://alphacentauri2.info/wiki/Victory_%28Economic%29.html), [Progenitor victory](https://alphacentauri2.info/wiki/Victory_%28Progenitor%29.html) | C/I, no blanket licence verified |
| G10 | [Expansion new features](https://strategywiki.org/wiki/Sid_Meier%27s_Alien_Crossfire/New_features), [Firaxis representative's v2.0 notes](https://groups.google.com/g/alt.games.firaxis.alpha-centauri/c/E22f5jucawI) | C and P (historical post); original prose not copied |
| G11 | [Game overview](https://en.wikipedia.org/wiki/Sid_Meier%27s_Alpha_Centauri) | C, Wikipedia CC BY-SA; facts only, no prose reuse |
| G12 | [Difficulty](https://alphacentauri2.info/wiki/Difficulty.html), [faction rules guide](https://alphacentauri2.info/wiki/Faction.txt_editing_guide.html) | C/I, no blanket licence verified |

## 6. Platform evidence used by planning

Khadas specifies S905Y4, four Cortex-A35 cores at 2 GHz, Mali-G31 MP2 and 2 GB
LPDDR4 for VIM1S. These are hardware specifications, not measurements of a working
Linux GLES stack or this port. [Khadas specification](https://dl.khadas.com/products/vim1s/specs/vim1s-specs.pdf)
(P, vendor documentation).

SDL2 documents `opengles2` and `software` renderer choices. Its keyboard-event
definition has no physical keyboard-instance field. Those facts motivate the
renderer fallback and explicit multi-device feasibility test; they do not prove
that device exclusivity is already solved. [SDL renderer selection](https://wiki.libsdl.org/SDL2/SDL_HINT_RENDER_DRIVER),
[SDL keyboard events](https://wiki.libsdl.org/SDL2/SDL_KeyboardEvent)
(P, SDL wiki CC BY 4.0).

## 7. Survey limits and follow-up

OPEN-001..OPEN-011 retain the rights/build/format/multiplayer questions above.
Public snippets marked I must be rechecked against original documentation or
owner-copy observations before defining parser behavior. Historical activity
dates are not asserted as current project health. No public survey can establish
absence of all prior art. OWN-1 is the single prerequisite for first-hand game
RE; OWN-2 covers the target hardware. No game archive, patch binary, original
rules table, font, screenshot or movie was added to this repository.
