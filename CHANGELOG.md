# Changelog

## 1.0.0-rc2

- Full MAME (`mamearcade`) is kept out of the core options unless `set_use_full_mame(true)` / `--full-mame` is given;
  a set only it verifies is answered with `fbneo` as a blind first try (message `full_mame_off`). The default core for
  `mame` is `mame2003_plus`, 32-bit Android is treated like 32-bit Linux, and a light core wins a tie against full MAME.

## 1.0.0-rc1

- Licence is now AGPL-3.0-or-later OR the commercial license.
- The shipped arcade pack no longer contains FBNeo data: it is built from MAME 0.289's own list plus the MAME 2003-Plus
  list (56,395 sets, 15.0 MB; the MAME 2010 list is left out because its license forbids commercial use). Against the
  291 Pegasus games and 116 EmuELEC archives we measured, recognition is 93.8% and 93.1% (96.6% and 84.5% with FBNeo
  data). FBNeo's dat can still be loaded by a user.
- Library entry points `survey_collection` and `plan_collection` (`poniaident/collection.h`), the same ones behind the
  `survey <root>` and `plan <pegasus-root>` commands.
- `survey <root>` and the `layout` API: tells a Pegasus collection (`metadata.pegasus.txt`, the core is declared per
  game) from an EmuELEC one (`gamelist.xml`, no core declared) from a bare pile of roms, classifies first-level
  folders (bios and other infrastructure, arcade systems and the dat family they imply, `arcade` as "no hint",
  console / computer folders, spelling variants) and reduces a Pegasus `launch` line to the core it names.

## 1.0.0-rc1

First release candidate.

- Identifies zip archives by the CRC32 + size of every file inside (only the zip directory is read, nothing is
  unpacked), against one or more MAME / FBNeo style xml dats.
- Answers per archive: which set it is, how sure (certain / probable / weak / unknown), what is missing and which zip
  holds it, and which emulator core to run, as an ordered list of up to three cores with blind fallbacks marked.
- Understands the shapes real collections come in: split romsets with parent and bios zips in the same folder, diff
  packages without their parent, merged packs, revisions of a set (translations and patches), renamed copies, and bios
  or device zips.
- Never reports an archive as a different game: a name no dat describes only gets the closest set as a weak hint.
- Reads the dat's own rating (good / imperfect / preliminary) and known-bad dumps, and ranks a core that rates a set
  "preliminary" behind any other core that takes it.
- Reads MAME's own `-listxml` output (about 50,000 machines) in under two seconds with no more than about 400 MB.
- Ships no dat, ROM or emulator core; see `NOTICE.md` and the "Getting the dats" section of the README.

- Answer packs (`poniaident pack`, `--pack`): the dats compiled once into a compact file, so matching needs no dat, no
  parsing and no network. The three common arcade dats become a 9.6 MB pack (about 2.7 MB compressed) that loads in
  0.25 s with about 80 MB; the results are byte for byte what the dats give.
- `scan -r` for a folder tree and `--ndjson` for line by line output with progress.
- Every sentence is a message code plus arguments (with an English fallback), so front ends can translate; the dat's
  title for each set is reported.
- `load_pack_memory` loads an answer pack that is already in memory (a resource embedded in the program) and refuses
  damaged buffers; `build_arcade_pack.py` builds the arcade pack and records its sources and hashes in
  `dat/MANIFEST.json`. Pulled in as a subproject, only the library is built.

Known limits: only zip archives (no 7z yet); identification is only as good as the dat you give it, and a dat has to
fit the ROM version; "complete" means the files match the dat, not that a core was run on them.
