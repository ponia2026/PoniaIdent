# PoniaIdent

English | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md)

ROM library identification and romset audit tool for arcade collections.

Console collections are only read for the core their front end declares (L0); content checks and the core order
(L1 to L3) cover arcade romsets so far.

Point it at a ROM folder and it tells you what each set actually is, which emulator core to run it with, and which
ROMs are missing or come from a different romset version. Identification is content-based (SHA1 or CRC32 + size over
every file inside the archive), so renamed folders and localized file names do not break it.

It is upstream of the dat-driven repair tools, not a replacement for them: clrmamepro and RomVault start from "you
already know which dat you want", PoniaIdent starts from "a pile of archives nobody can name".

Ships no emulator cores, no ROMs and no dat files. It is not part of the PoniaEmu project.

## Which core: four layers, one answer

The core a game should run with is answered from four layers, each one able to overrule the one before it:

| Layer | Question | Source |
|---|---|---|
| **L0** declaration | which core does the front end itself name? | Pegasus `launch`, gamelist `<core>`, EmuELEC folder layout, `metadata.ponia.txt` |
| **L1** name | what does the set's name say? | MAME driver of the romset name → platform, core order, the romsets it depends on |
| **L2** content | are the files the right ones? | dat check of every file; marks and breaks ties, never reorders cores |
| **L3** real runs | did the core actually start this game? | runs this project made (`dat/l3/l3_results.tsv`), and the game's own `x-core-tested` lines |

`poniaident resolve` (and `resolve_core` in the library) gives the one answer. A front end picks how deep to go: a
player that must start fast uses L0 + L1, a desktop tool goes to L3. On 225 playable arcade games, L0 alone picked a
working core for 185, L0 + L1 for 209.

```
$ poniaident resolve "MAME ACT" --target android-v8a
ARCHIVE                        CORE           SURE    BY  L0             L1             L2             L3
runark.zip                     mamearcade     high    L1  -              mamearcade     mamearcade     mamearcade
batmanfr.zip                   mame2003_plus  high    L1  -              mame2003_plus  mame2003_plus  mame2003_plus
wofa.zip                       mamearcade     high    L3  -              fbneo          fbneo          mamearcade
```

`BY` is the layer that settled it: `wofa.zip` is a CPS1 set (fbneo first by name), but the real runs on that build
started it with full MAME.

## Preview: auditing a folder

A folder of arcade zips, scanned (`poniaident scan <folder> --pack arcade.pidb`):

```
ARCHIVE                          SCORE  CONFIDENCE SYSTEM         CORE       SET (missing)
-------------------------------- ------ --------- --------       ---------- ----------------------------------------
1941.zip                         0.81   certain   cps1           fbneo      1941  (merged pack, +34 extra files)
1944j.zip                        1.00   certain   cps2           fbneo      1944j  [alt: mame2003_plus mame2010]  (diff pack 3/3)  needs 1944.zip:15
19xxjr2.zip                      0.94   probable  cps2           fbneo      19xxjr2  [alt: mame2003_plus mame2010]  (revision of 19xxjr2: 12 files differ)
2020bb.zip                       0.44   weak      neogeo         mame2010   2020bb  [alt: fbneo mame2003_plus]  (-24/33)  needs neogeo.zip:24 (bios)
bgaregga.zip                     0.79   certain   battleg        fbneo      bgaregga  (merged pack, +22 extra files)
ffightae.zip                     0.72   probable  cps1           fbneo      ffightae  [alt: mame2003_plus mame2010]  (-3/9)  needs ffight.zip:3

6 archives: 3 certain, 2 probable, 1 weak, 0 unknown
```

Reading a row: `1944j.zip` is the set `1944j`, a package that holds only what differs from its parent, so it also says
which zip it still needs (`1944.zip`). `19xxjr2.zip` carries the set's file names but twelve of the files were changed
(a translation or a patch), so it is a probable match and the core may refuse it. `2020bb.zip` is incomplete here only
because the Neo Geo bios zip is not in the folder. The `CORE` column here is what the dat alone says; for the core to
run, use `resolution` (below).

The same scan as JSON (`--json`, or one object per line with `--ndjson`) carries, per archive, the candidates with their
completeness, what is missing and where it lives, and the dat's title for the set. With the L1 index next to the program
it also carries `resolution` (the answer of `resolve`) and `dependencies` (each romset the set needs, whether a zip of
that name is nearby, and whether it is likely needed). Every explanation is a message code plus arguments, with English
text next to it, so a front end can translate it.

## Download

Each release has three packages, every one with the program, `romset_to_sourcefile.pidx` (the L1 index),
`emuelec_systems.tsv`, `l3_results.tsv`, `METADATA.md` and the license files:

| Package | Runs on |
|---|---|
| `poniaident-<version>-windows-x64.zip` | Windows 10 1903 or later, x64 |
| `poniaident-<version>-linux-x86_64.tar.gz` | any x86_64 Linux (fully static) |
| `poniaident-<version>-linux-arm64.tar.gz` | any 64-bit ARM Linux (fully static) |

No answer pack (`poniaident.pidb`) is included: build one from your own dats (below) for L2.

## Status

1.0.0, the first release (`CHANGELOG.md` lists what each version changed). The engine and the command line tool are
feature complete for zip archives. Design notes live in `docs/` on the author's machine and are deliberately not
tracked in this repository.

## Build and use

```
cmake -S prototype -B prototype/build && cmake --build prototype/build
prototype/build/poniaident resolve <folder|archive> [--pegasus-root <root>] [--max-layer 0-3] [--target <build>] [--json]
prototype/build/poniaident pack <out.pidb> --dat <dat.xml> [--dat <another.xml> ...]
prototype/build/poniaident scan <folder> [--pack <file.pidb> | --dat <dat.xml> ...] [-r] [--json | --ndjson] [--all]
prototype/build/poniaident identify <archive.zip> [--pack <file.pidb> | --dat <dat.xml> ...] [--json]
prototype/build/poniaident declare <root> [--json]       (L0 only)
prototype/build/poniaident platform <folder> [--json]    (L1 only)
```

`--target` names the build the answer is for (`windows-x64`, `linux-x86_64`, `linux-arm64`, `linux-armhf`,
`android-v8a`, `android-v7a`): L3 runs count fully only on the build they were made on. `--no-full-mame` when that
build does not ship the full MAME core. `resolve`, `scan` and `identify` read the `metadata.ponia.txt` next to each
archive (`--no-metadata` to skip it).

What L2 matches against is either an **answer pack** (`--pack`) or the dats themselves (`--dat`). A pack is the
compact, offline form of one or more dats: every set with its parent, rating, title and rom list (name, size, crc32),
and nothing else. `poniaident pack` builds one from dats once; after that no dat, no parsing and no network is needed,
and a pack of the three common arcade dats loads in a quarter of a second with about 80 MB, where the dats themselves
take twice that. Without `--pack` and `--dat`, the `poniaident.pidb` next to the program is used.

Every `--dat` is a MAME-listxml or Logiqx style xml. Give it every dat that might describe your collection: a set that
two dats both describe is judged against each, and the answer says which dat explains it. The dat's version has to fit
the ROMs: a collection built for MAME 0.139 is described by a 0.139-era dat, not by today's.

`poniaident scan` reads only the zip directories (nothing is unpacked), so a folder of a thousand archives takes seconds.
`-r` scans the folders below as well, one folder at a time (a split romset is complete only together with the zips next
to it). `--ndjson` writes one JSON object per line as the scan goes - `header`, then `archive` lines followed by a
`folder` line for each folder, then `summary` - so a front end can show progress.

## Getting the dats

PoniaIdent never ships dats. They are fetched on your own machine from the upstream project:

- **FBNeo** (optional, user's own machine only; its license is non-commercial, so it is not part of any shipped
  pack): `libretro/FBNeo`, folder `dats/`, `FinalBurn Neo (ClrMame Pro XML, Arcade only).dat`. The fetch script pins a
  commit instead of following `master`: it asks the GitHub API for the current `master` SHA (or takes `-Ref <sha>`),
  downloads each file from `raw.githubusercontent.com/<sha>/dats/`, checks the size against the API's, computes
  SHA-256, copies it to the destination, recomputes the hash after the copy, rejects a file whose head, middle or tail
  4 KB block is all zeros (a damaged copy), and writes `MANIFEST.json` with the commit, date, set count, size and hash
  of every file. `-All` fetches every `*.dat` in that folder.
- **MAME** (`mame.xml`): produced by the MAME build you want to match, with `mame -listxml > mame.xml` (about 12 s,
  ~320 MB for 0.289, ~50,000 machines). `MANIFEST.json` records the MAME version it came from.
- **Older MAME generations** (mame2003-plus, mame2010 and so on): use the matching `-listxml` of that version, or the
  xml published with the libretro core. Check the file is complete; a truncated xml silently describes fewer sets.

`dat/` is git-ignored except the tables this repository tracks on purpose (`dat/README.md` lists them): the L1 index
sources, the EmuELEC system table, the L3 results and `MANIFEST.json`.

## For front ends

- `INTEGRATION.md`: the four layers and which ones a front end uses (PoniaEmu: L0 + L1, no answer pack), linking the
  library or calling the command line, `resolve_core`, dependencies, what is not covered yet.
- `METADATA.md`: the core fields of a Ponia metadata file (`x-core`, `x-core-default`, `x-core-tested`, the generator
  line), who may rewrite a file, and what counts as an `ok` or `fails` run. PoniaIdent owns this definition; programs
  that write or read the fields follow it.
- `Migration.md`: the data files you ship and how to credit them.

## Licensing

Dual-licensed: **AGPL-3.0-or-later** for open-source use, or a **commercial license** for closed products and paid
distributions. The L3 results and the other tables this project makes are under the same terms as the code.

- `LICENSING.md` - which option applies, what is out of scope, the header every source file must carry, contribution policy
- `LICENSE` - full text of AGPL-3.0-or-later
- `LICENSE-COMMERCIAL.md` - commercial terms and how to obtain one
- `NOTICE.md` - third-party components, and what is never included
- `PACK-LICENSE.md`, `ATTRIBUTION.md` - terms and credits of the answer pack (a release attachment, not in git)

A paid edition, if released, is a separate proprietary program: it is not in this repository, it runs the free command
line tool as a separate process, and it does not link against this code.

SPDX-License-Identifier: `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial`

Copyright (c) 2026 Ponia.
