# Migration notes: L0 / L1 data and licensing

For PoniaEmu and any other repository (including ones outside this organization) that
embeds PoniaIdent or ships its data files. This is a practical summary, not legal advice.

## 1. What is new

| Layer | Code | Data it reads | Cost |
|---|---|---|---|
| L0 front end declaration | `declaration.h` (`declare_pegasus`, `declare_emuelec`, `rank_emuelec`) | `emuelec_systems.tsv` (EmuELEC only) | folder names and small text files |
| L1 platform attribution | `platform.h` (`PlatformIndex::classify`) | `romset_to_sourcefile.pidx` (or `.tsv`) | file name only, no archive is opened |

Command line: `poniaident declare <root>` and `poniaident platform <folder|archive>`.
`poniaident platform <x> --index romset_to_sourcefile.tsv --write-index romset_to_sourcefile.pidx`
converts the text index to the compact binary one that front ends should ship.

`PlatformIndex::classify` now returns a `const Platform&` owned by the index (it used to return a
copy). Keep the index alive while you use the result. `Platform` also carries `system` (hardware
family, the same words L2 uses) and `cores` (cores to try, by platform rules); MAME device
definitions get the bucket `device` with no core. `PlatformIndex::add` returns `bool` and refuses to
edit an index loaded from a binary file. A `.pidx` whose names are not strictly sorted is refused.

L0: `PegasusDeclareSummary` and `EmuelecResult` report `problems` (unreadable files, an interrupted
walk) instead of dropping them silently. Year-versioned MAME cores in a Pegasus `launch`
(`mame2003`, `mame2015`, `mame2016`) keep their own names instead of being read as full MAME.

How a front end calls all of this: [`INTEGRATION.md`](INTEGRATION.md).

## 2. Files you may ship, and where each comes from

| File | Content | Source | License of the source |
|---|---|---|---|
| `romset_to_sourcefile.tsv` / `.pidx` | romset name -> MAME driver file (`sf2ce` -> `capcom/cps1.cpp`) | `mame -listxml`, MAME 0.289 | GPL-2.0-or-later (BSD-3-Clause for parts) |
| `romset_dependencies.tsv` (packed into the `.pidx`) | romset name -> the romsets it needs (`primglex` -> `namcoc76`, `mslug` -> `neogeo`), with a kind | `mame -listxml`, MAME 0.289 (`cloneof`, `romof`, `device_ref`) | GPL-2.0-or-later (BSD-3-Clause for parts) |
| `emuelec_systems.tsv` | system names and core lists per EmuELEC release | upstream `es_systems.cfg` (v3.9 to v4.7) / `es_systems.json` (v4.8), under `packages/sx05re/emuelec-emulationstation/config/` at each tag | GPL-2.0-or-later (EmuELEC original files, per the EmuELEC README); see §6.1 for the distribution's extra terms |
| `l3_results.tsv` (`dat/l3/`) | L3: romset name + content hash + core -> how many real runs started and how many did not, per batch and build | runs this project made on its own hardware (`prototype/tools/l3_add_runs.py`) | this project's own measurements: `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial`, like the code |

These files hold facts only: names, file paths, core names, and for L3 a 16 digit content hash and
run counts. They hold **no ROM lists, no CRC values of single files, no descriptions and no game
titles**, and no information about any person or machine.

## 3. Why shipping them is fine for a free, open source front end

- PoniaEmu is free and open source, following the Pegasus Frontend policy (GPL-3.0).
- GPL-2.0-or-later material can be used under GPL-3.0, so MAME-derived data and a GPL-3.0
  front end do not conflict.
- PoniaIdent's engine is offered as AGPL-3.0-or-later (or under a separate commercial license).
  AGPL-3.0 code may be combined with GPL-3.0 code. A front end that follows this note uses the
  AGPL side only.
- The index is read at run time as a separate file. It is not compiled into the executable.

## 4. What you must do

1. **Credit the source.** Put this (or equivalent) in `THIRD-PARTY.md` or the About page:

   > Platform index generated from MAME 0.289 (`mame -listxml`), GPL-2.0-or-later.
   > https://github.com/mamedev/mame/tree/mame0289

   > System table generated from EmuELEC `es_systems` definitions (v3.9 to v4.8), GPL-2.0-or-later.
   > https://github.com/EmuELEC/EmuELEC

   A link to the tagged source is enough as the credit. Use the version tag, not `master`.
2. **Ship the license text**, not only a link: `licenses/MAME-COPYING.txt` (GPL-2.0 text), and the
   same GPL-2.0 text for EmuELEC if you ship `emuelec_systems.tsv`.
3. **Do not claim affiliation** with MAME, EmuELEC or Pegasus. Use their names only to say where
   the data came from.
4. **Record provenance** when you regenerate: source file name, MAME version and a hash, as
   `dat/MANIFEST.json` does for the answer pack.

## 5. What you must not do

- **Do not add FBNeo data to the index.** FBNeo's license forbids selling and asking for donations.
  That is an extra restriction that GPL redistribution cannot carry, even for a free product.
  Keep FBNeo's dat out of every file you ship. The index is built from MAME only, and
  `dat/index/` must never receive names copied from an FBNeo dat.
- **Do not ship the dats themselves** (`mame.xml`, `fbneo_arcade.dat`, MAME 2003-Plus or 2010
  XML) in an application package. The repository keeps them out of version control for the same
  reason. Users bring their own, or the answer pack is distributed separately with
  `PACK-LICENSE.md` and `ATTRIBUTION.md`.
- **Do not mix other sources into the index without recording them.** CC BY-SA 4.0 data
  (libretro-database) may be added only if each entry's origin is tracked and the attribution and
  share-alike terms are met.

## 6. EmuELEC terms, and if you are not PoniaEmu

### 6.1 EmuELEC

The EmuELEC README states that its original files are GPL-2.0-or-later, and adds two terms for the
distribution as a whole:

- the distribution contains non-commercial emulators and cores, so it may not be sold, bundled or
  included in commercial products (devices, applications or anything similar);
- EmuELEC logos, videos, images and branding may not be used in a commercial application without
  permission.

For a free, open source front end, shipping `emuelec_systems.tsv` (system and core names extracted from
GPL-2.0-or-later files) is fine. **Never use EmuELEC logos, screenshots or other branding**; credit it in
text with a link. A commercial product should not ship this table: read the user's own
`/storage/.config/emulationstation/es_systems.cfg` on the device instead, or skip the EmuELEC fingerprint.

### 6.2 Other projects

- A closed source product can use the index under GPL-2.0-or-later terms only if it keeps the
  data a separate, replaceable file and respects the credit and license-text rules above. If in
  doubt, generate your own index from `mame -listxml` with `tools/build_platform_index.py`; the
  list of romset names and driver paths is then yours to produce, from a program you licensed.
- If you use PoniaIdent's engine in a closed source product, you need the commercial license
  (`LICENSE-COMMERCIAL.md`). The data rules above apply either way.

## 7. Limits of what L1 answers

L1 answers "which platform", not "is this ROM correct". About 93% of a typical arcade collection
is covered; the rest (mostly hacks and bootlegs MAME does not list) comes back as `unknown`.
A cheap lookup is not a verification: use L2 (dat check) or L3 (a real load) when you need one.
