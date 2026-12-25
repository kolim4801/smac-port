# Legal & clean-room position

1. **Independence.** smac-port is an independent fan project for interoperability.
   It is not affiliated with, endorsed by or sponsored by Firaxis Games, 2K, Electronic
   Arts or GOG. "Sid Meier's Alpha Centauri", "Alien Crossfire" and related marks belong
   to their owners and are used only to describe compatibility.
2. **No game content.** This repository and release packages contain no proprietary
   game code, data, art, audio, video or game strings. Compatibility names are used
   only as described in §1. You need your own legally purchased copy (owner uses the GOG
   edition of Sid Meier's Alpha Centauri including Alien Crossfire). Game data is
   verified by hash and extracted to a user data dir; the original install is never
   modified; nothing is redistributed.
3. **Clean-room discipline.** Original binaries are analyzed for facts only
   (formats/behavior). No decompiled code, pseudocode or binary snippets enter the
   repository; implementation happens from prose notes in docs/formats/*.md. See
   MASTER-PLAN §2 for the threat model.
4. **Community sources.** Published modding/patch knowledge (unofficial patches,
   graphics patches, scenario communities) is read and digested; their code/data are
   never copied in; licences of quoted facts are noted in
   docs/formats/research-notes.md.
5. **Fixtures.** Public test fixtures in tests/ are author-created synthetic data.
   Owner-derived fixtures, saves, game text and reference captures remain private,
   outside git and release packages; opt-in owner-corpus tests read private data.
6. **Licences.** Our code: GPL-3.0-or-later. Our docs: CC BY 4.0. Optional runtime
   dependencies (e.g. video codec libraries via dlopen) are never bundled; nothing LGPL
   is linked statically into release binaries.
7. **Compatibility scope.** Local hotseat supports up to 7 humans mixed with AI, lossless plaintext and obfuscated multiplayer legacy v86 `.sav`/`.SC` interchange, offline passworded `.smacpbem` PBEM turns, and peer-hosted LAN TCP 7744 / UDP 7745 discovery/relay with turn-sync verification. Optional side-by-side split-screen mode and a self-hosted TCP matchmaker/lobby server (`--matchmaker`, `--lobby`, default port 7746) are included; no hosted central service is operated by this project. Parity claims must carry this qualification; unqualified “full parity” is not claimed.
   Plaintext and obfuscated multiplayer legacy v86 `.sav`/`.SC` decoding and bit-exact lossless export are implemented and verified across synthetic tests, 16/16 owner `.SC` scenarios, and 6/6 owner `.sav` fixtures, including SMAX 2-human hotseat saves. The v0.3.0 immersion features read the owner's media and text at runtime under the same clean-room and no-redistribution rules above.
