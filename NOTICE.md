# NOTICE

## Third-party components

None yet. Every third-party component added later must be listed here with its license and a link to the license text,
and must be compatible with both options in `LICENSING.md` (AGPL-3.0-or-later and the commercial license).

Planned and acceptable:

- A zip reader (minizip-ng or libarchive, BSD style) - archive access only.
- An optional 7z reader, added after the first release.

## Answer packs

An answer pack (`poniaident pack`) holds only facts read from dats: set names, titles, file names, sizes and crc32
values; no ROM data and no dat file. The arcade pack used by the free front end is built with
`prototype/tools/build_arcade_pack.py` from these lists, and `dat/MANIFEST.json` records their hashes:

- MAME's `-listxml` output (MAME 0.289, mamedev/mame; GPL-2.0-or-later since 0.172),
- the MAME 2003-Plus list published in libretro/libretro-database (`metadat/mame/`, CC BY-SA 4.0) and with the
  mame2003-plus core.

The MAME 2010 list is not used: it comes from MAME 0.139, whose license forbids commercial use and has no clause
freeing the information in it.

The pack's own terms are in `PACK-LICENSE.md` (CC BY-SA 4.0) and its credits in `ATTRIBUTION.md`.

No FBNeo data is used in the shipped pack: FBNeo's license forbids commercial use, and this project does not want
that term in anything it ships. FBNeo's own dat can still be loaded by a user on their own machine.

This repository and the engine's releases contain **no dat and no pack**. A front end that embeds a pack does so under
its own responsibility, credits these sources, and credits the MAME lists, and keeps `PACK-LICENSE.md` and `ATTRIBUTION.md` with it. **Whether redistributing the
pack is covered by those terms has not been checked by anyone qualified**; do not ship it in a commercial product before it has been, and do not ship a pack built from other sources.

Not bundled, by design:

- **Romset metadata files (MAME / FBNeo dat or xml) are not shipped with this software.** The user imports a dat file
  (the engine reads dats directly), or a front end embeds a pack as described above. When a dat is loaded, the
  tool can report its source and version.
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
