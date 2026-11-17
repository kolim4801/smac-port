# Legal & clean-room position

1. **Independence.** smac-port is an independent fan project for interoperability.
   It is not affiliated with, endorsed by or sponsored by Firaxis Games, 2K, Electronic
   Arts or GOG. "Sid Meier's Alpha Centauri", "Alien Crossfire" and related marks belong
   to their owners and are used only to describe compatibility.
2. **No game content.** This repository contains no game code, data, art, audio, video,
   text or trademarks. You need your own legally purchased copy (owner uses the GOG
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
5. **Fixtures.** Test fixtures in tests/ are derived structured dumps of the owner's
   own files used only for format verification in tests; they are not redistributed in
   releases (kept out of dist artefacts).
6. **Licences.** Our code: GPL-3.0-or-later. Our docs: CC BY 4.0. Optional runtime
   dependencies (e.g. video codec libraries via dlopen) are never bundled; nothing LGPL
   is linked statically into release binaries.
