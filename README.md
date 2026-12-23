# PoniaIdent

ROM library identification and romset audit tool for arcade and console collections.

Point it at a ROM folder and it tells you what each set actually is, which emulator core it needs, and which ROMs are
missing or come from a different romset version. Identification is content-based (SHA1 or CRC32 + size over every file
inside the archive), so renamed folders and localized file names do not break it.

It is upstream of the dat-driven repair tools, not a replacement for them: clrmamepro and RomVault start from "you
already know which dat you want", PoniaIdent starts from "a pile of archives nobody can name".

Ships no emulator cores, no ROMs and no romset metadata. It is not part of the PoniaEmu project.

## Status

1.0.0 release candidate 1. The engine and the command line tool are feature complete for zip archives; the JSON output
may still change before 1.0.0. See `CHANGELOG.md` for what is in and what is not. Design notes live in `docs/` on the
author's machine and are deliberately not tracked in this repository.

## Build and use

```
cmake -S prototype -B prototype/build && cmake --build prototype/build
prototype/build/poniaident pack <out.pidb> --dat <dat.xml> [--dat <another.xml> ...]
prototype/build/poniaident scan <folder> [--pack <file.pidb> | --dat <dat.xml> ...] [-r] [--json | --ndjson] [--all] [--system mame|fbneo]
prototype/build/poniaident identify <archive.zip> [--pack <file.pidb> | --dat <dat.xml> ...] [--json]
```

What the engine matches against is either an **answer pack** (`--pack`) or the dats themselves (`--dat`). A pack is the
compact, offline form of one or more dats: every set with its parent, rating, title and rom list (name, size, crc32),
and nothing else. `poniaident pack` builds one from dats once; after that no dat, no parsing and no network is needed,
and a pack of the three common arcade dats loads in a quarter of a second with about 80 MB, where the dats themselves
take twice that. Without `--pack` and `--dat`, the `poniaident.pidb` next to the program is used.

Every `--dat` is a MAME-listxml or Logiqx style xml. Give it every dat that might describe your collection: a set that
two dats both describe is judged against each, and the answer says which dat (and so which core) explains it. The dat's
version has to fit the ROMs: a collection built for MAME 0.139 is described by a 0.139-era dat, not by today's.

`poniaident scan` reads only the zip directories (nothing is unpacked), so a folder of a thousand archives takes seconds.
`-r` scans the folders below as well, one folder at a time (a split romset is complete only together with the zips next
to it). `--ndjson` writes one JSON object per line as the scan goes - `header`, then `archive` lines followed by a
`folder` line for each folder, then `summary` - so a front end can show progress. Everything the engine says to a person
is a message code plus arguments (`reason`, `reason_msg`, `notes`), with English text next to it, so a front end can
translate it.

## Getting the dats

PoniaIdent never ships dats. They are fetched on your own machine from the upstream project:

- **FBNeo** (`libretro/FBNeo`, folder `dats/`): `FinalBurn Neo (ClrMame Pro XML, Arcade only).dat` and
  `... Neogeo only).dat`. The fetch script pins a commit instead of following `master`: it asks the GitHub API for
  the current `master` SHA (or takes `-Ref <sha>`), downloads each file from `raw.githubusercontent.com/<sha>/dats/`,
  checks the size against the API's, computes SHA-256, copies it to the destination, recomputes the hash after the copy,
  rejects a file whose head, middle or tail 4 KB block is all zeros (a damaged copy), and writes `MANIFEST.json` with the
  commit, date, set count, size and hash of every file. `-All` fetches every `*.dat` in that folder.
- **MAME** (`mame.xml`): produced by the MAME build you want to match, with `mame -listxml > mame.xml` (about 12 s,
  ~320 MB for 0.289, ~50,000 machines). `MANIFEST.json` records the MAME version it came from.
- **Older MAME generations** (mame2003-plus, mame2010 and so on): use the matching `-listxml` of that version, or the
  xml published with the libretro core. Check the file is complete; a truncated xml silently describes fewer sets.

`dat/` is git-ignored except `dat/MANIFEST.json`, which pins the versions used for the numbers we publish.

## Licensing

Dual-licensed: **GPL-3.0-or-later** for open-source use, or a **commercial license** for closed products and paid
distributions.

- `LICENSING.md` - which option applies, what is out of scope, the header every source file must carry, contribution policy
- `LICENSE` - full text of GPL-3.0-or-later
- `LICENSE-COMMERCIAL.md` - commercial terms and how to obtain one
- `NOTICE.md` - third-party components, and what is never included

A paid edition, if released, is a separate proprietary program: it is not in this repository, it runs the free command
line tool as a separate process, and it does not link against this code.

SPDX-License-Identifier: `GPL-3.0-or-later OR LicenseRef-Ponia-Commercial`

Copyright (c) 2026 Ponia.
