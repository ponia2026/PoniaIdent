# NOTICE

## Third-party components

None yet. Every third-party component added later must be listed here with its license and a link to the license text,
and must be compatible with both options in `LICENSING.md` (GPL-3.0-or-later and the commercial license).

Planned and acceptable:

- A zip reader (minizip-ng or libarchive, BSD style) - archive access only.
- An optional 7z reader, added after the first release.

An answer pack (`poniaident pack`) is built from dats on the user's own machine and holds only facts read from them:
set names, titles, file names, sizes and crc32 values. This repository contains no prebuilt pack; whether and how one is
distributed is decided separately, and has to respect the terms of the dats it came from.

Not bundled, by design:

- **Romset metadata (MAME / FBNeo dat or xml) is never shipped with this software.** The user imports a dat file, or the
  tool downloads it on the user's machine from the URL published by the upstream project. Those projects license their
  data on their own terms, and embedding it would carry that license into a commercial product. When the tool fetches a
  dat at runtime, it records the source URL and version in the report it produces.
- Emulator cores, in source or binary form. This project does not emulate anything.
- ROM, BIOS or key files, and any code that fetches them.

Never acceptable:

- Code copied from PoniaEmu, Pegasus Frontend or another GPL project: it cannot be sold under the commercial option.

## Affiliation

PoniaIdent is an independent product by the author of PoniaEmu. It is not part of the PoniaEmu project, is not
endorsed by it, and shares no license with it. PoniaEmu is distributed separately under GPL-3.0 and takes no money in
any form, which is why the two are kept apart at the level of money and advertising rather than pretending to be
unrelated companies.

MAME, FBNeo, libretro and RetroArch are names of their respective projects. They are referenced here only to describe
file formats this tool reads, and imply no affiliation or endorsement.
