# Integrating PoniaIdent (for PoniaEmu and other front ends)

What PoniaIdent gives a front end, how to call it, and where the boundaries are. The version is 1.0.0.
Data provenance and licensing for the files you ship are in [`Migration.md`](Migration.md). The core fields of
the Ponia metadata file (`x-core`, `x-core-default`, `x-core-tested`, the `generator` line) are defined in
[`METADATA.md`](METADATA.md).

## Four layers, and which ones a front end uses

| Layer | Question | Reads | Cost (about 3,000 archives) | Who uses it |
|---|---|---|---|---|
| **L0** front end declaration | which core does the front end itself name? | `metadata.pegasus.txt`, `gamelist.xml`, folder names | under 100 ms | PoniaEmu, PoniaMDM |
| **L1** platform attribution | which hardware platform is this romset, and which cores to try? | the archive **file name** only | a few ms, index loads in about 5 ms | PoniaEmu, PoniaMDM |
| **L2** dat check | does the content match what a core expects? | every zip's directory (names, sizes, crc32) against a dat | seconds, plus a 15 MB answer pack | PoniaMDM (desktop) |
| **L3** real run | does the core actually load it? | `dat/l3/l3_results.tsv`, runs this project made | a few ms | anyone; with L2 by content, without it by romset name |

**PoniaEmu uses L0 and L1 only**, through `resolve_core` with `max_layer = L1` (below). It ships the L1 index (about
1.2 MB), not the 15 MB answer pack, and never opens an archive.
On Android every file opened through the storage framework costs 5 to 20 ms, so L2 (which opens every zip) would add a
minute per scan; L0 and L1 read only names. The price is that PoniaEmu does not verify ROM content: a romset with the
right name but wrong files is only caught when the core refuses it. L2 belongs to the desktop tool, which writes its
findings back into the front end's metadata. L3 can be read without L2: by romset name it gives the rollup (any
content version of the set on a core, never better than `medium`).

## One answer: `resolve_core` (L0 to L3)

The layers are not separate opinions for the front end to weigh: PoniaIdent combines them. Give `resolve_core` what
the layers you can afford produced, say how deep it may go (`max_layer`), and it answers with one core, how sure it is
and which layer decided. L0, L1 and L3 decide the order, each later one outweighing the earlier ones; L2 stands
beside them (it says whether the files are right, not whether a core starts them):

```cpp
#include <poniaident/resolve.h>

poniaident::ResolveInput in;
in.path = "/storage/roms/MAME ACT/batmanfr.zip";
in.target = poniaident::Target::AndroidV8a;
in.max_layer = poniaident::Layer::L1;        // PoniaEmu: L0 + L1
in.allow_full_mame = true;                   // the build ships mamearcade (32-bit builds too: L3 says how it runs)
in.declaration = &declaration;               // L0: this game's Declaration, or nullptr
in.platform = &index.classify(in.path);      // L1
// in.identification = &identification;      // L2: Identifier::identify(), desktop tools
// in.l3 = &results;                         // L3: dat/l3/l3_results.tsv (without L2, the rollup by romset name)
// in.tested = metadata_cores(...).tested;   // L3 for this game: its x-core-tested lines (METADATA.md)
const poniaident::Resolution r = poniaident::resolve_core(in);
// r.core        "mame2003_plus"
// r.confidence  high | medium | low | none
// r.decided_by  Layer::L1 (the last layer that changed the first core)
// r.options     every core, best first, each with what each layer said about it: launch them in this order
// r.layers[k]   the answer had the front end stopped at layer k ("L0 said mamearcade, L1 changed it")
// r.reason_msg / r.notes   translatable messages ("mame2003_plus replaces the declared core mamearcade; decided by L1")
```

How the layers weigh (`resolve.h` has the numbers):

| Layer | Evidence | Can replace |
|---|---|---|
| L0 | a game-level launch / `<core>` (pinned) | only a failure of this content on that core (L3) |
| L0 | the collection's launch, EmuELEC candidates | it is a default: any later layer with evidence |
| L1 | a driver rule (known from real runs: ST-V starts on `mame2003_plus`, not on full MAME) | a collection default; only L3 moves it |
| L1 | the general order for the bucket | nothing: it only breaks ties |
| L2 | the core's dat accounts for the archive (or partly) | nothing. It is shown on every core, raises the confidence of the first one, and decides only between cores that are otherwise level |
| L3 | real runs: high goes first, fails goes last | everything, a pinned choice included (an older version of the set failing does not unpin) |

Why L2 does not reorder: cores start romsets their own dat does not describe (translations and hacks: the core only
needs the file names, a changed file is a warning) and fail on boards their dat lists in full (ST-V matches the full
MAME dat completely and does not start on it). L2's own job is the content: what is missing, which set an archive
really holds, the L3 key.

Against 225 playable games of a Pegasus arcade collection, the first core was right for 185 with L0 alone and 209
with L0 + L1 (a suggestion that was tried and failed: 38 and 13 games); L0 to L2 gives the same order, and its
confidence separates them: 152 of 157 `high` answers were right, 29 of 35 `medium`. The remaining failures are
single games of drivers full MAME does not start; that is what L3 is for.

**From a Ponia metadata file.** A front end that reads `metadata.ponia.txt` (PoniaEmu) gets L0 and this game's
own runs from `metadata.h` (fields as in [`METADATA.md`](METADATA.md)): `read_metadata(text, file)` parses the
file, `metadata_cores(file)` gives every game's evidence; set `in.declaration = &cores.declaration` (when
`cores.declared`) and `in.tested = cores.tested`. `x-core` of a file with a generator line is pinned,
`x-core-default` (and `x-core` of an older file) is a default, `x-core-tested` is L3 for this game, read for the
build: use `max_layer = L3` to include it. When writing: `may_rewrite(file, "PoniaEmu")` says whether the whole file
is yours to rewrite (older PoniaEmu conversions have no generator line, so they are not); otherwise change only
`x-core-tested`, with `merge_tested()`, which keeps everyone else's lines. `build_target()` (`core_choice.h`) gives
the `--target` name of the build being compiled; pass your own when it is wrong (a 32-bit build on a 64-bit system).

The command line does the same: `poniaident resolve <folder|archive> --pegasus-root <root> --max-layer 1 --json`.
It also reads the `metadata.ponia.txt` in each archive's folder (`--no-metadata` to skip it); its runs count at
`--max-layer 3`.
Without `--target` it answers for a 64-bit build; `--no-full-mame` when the build does not ship full MAME. The rules
are the same on every build, 32-bit ones included: full MAME is left out only when the build does not ship it, and
how it runs on a build is what that build's L3 runs say.

## Boundaries (please keep them)

- **License.** The engine and CLI are `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial`. PoniaEmu is GPL-3.0, and GPLv3 and
  AGPLv3 may be combined (AGPL section 13), so using the AGPL option is fine. Keep the SPDX headers.
- **One way only.** Code flows PoniaIdent -> PoniaEmu, never back. Do not copy PoniaEmu or Pegasus code into
  PoniaIdent, and do not vendor the engine into the PoniaEmu tree: a pull request that touches vendored engine files
  would leave those lines GPL-only. Depend on a **tagged release** instead (below).
- **Data rules.** What may ship and how to credit it: [`Migration.md`](Migration.md). Never add FBNeo data to anything you ship.

## Building against it

No dependencies, C++17. The engine's own code has no `throw`; building it with `-fno-exceptions` has not been tested.
A static library plus headers. Pin a tag (a commit hash until the first tag exists); do not copy sources:

```cmake
include(FetchContent)
FetchContent_Declare(poniaident
  GIT_REPOSITORY https://github.com/ponia2026/PoniaIdent.git
  GIT_TAG        <a released tag, or a commit hash until the first release>
  SOURCE_SUBDIR  prototype)
FetchContent_MakeAvailable(poniaident)
target_link_libraries(poniaemu PRIVATE poniaident)   # headers: <poniaident/platform.h> ...
```

`FetchContent` clones at configure time, so the build machine needs git and network then. Pulled in as a subproject,
only the library is built (no command line tool, no tests).

The engine takes file system paths (`std::string`, opened with the standard library). It does not take file descriptors
or Android `content://` URIs: on Android, hand it a real path, or read the names yourself and pass them in (L1 needs
only names; `rank_emuelec` takes a list of folder names).

**Paths are UTF-8, on every system.** Every path you pass in and every path the engine returns is a UTF-8
`std::string`. On Windows the standard file functions follow the process code page, so an executable that links the
engine must run with the UTF-8 code page: embed a manifest with `<activeCodePage>UTF-8</activeCodePage>` (Windows 10
1903 or later), as `prototype/src/cli/poniaident.manifest` does for the command line tool and the tests. Without it,
folders such as `街機` or file names such as `快打旋風.zip` are not found. `tests/unicode_path_test.cpp` and
`tests/cli_unicode_check.py` check this on every build.

**Ready-made executables.** CI builds and tests the command line tool on every push and attaches three packages to the
GitHub release of each version tag:

| Package | What runs it |
|---|---|
| `poniaident-<version>-windows-x64.zip` | Windows 10 1903 or later, x64; static runtime, no Visual C++ redistributable needed |
| `poniaident-<version>-linux-x86_64.tar.gz` | any x86_64 Linux; fully static, no library needed |
| `poniaident-<version>-linux-arm64.tar.gz` | any 64-bit ARM Linux (Armbian boxes, Raspberry Pi OS 64-bit); fully static |

Each holds the executable, the license files and the data files that may be shipped: the L1 index
`romset_to_sourcefile.pidx` (with its dependency table), `emuelec_systems.tsv` and the L3 results `l3_results.tsv`. The
program finds them next to itself, so `platform`, `declare` and `resolve --max-layer 1` work as unpacked; L2 also needs
the answer pack, released on its own. A desktop app such as PoniaMDM calls the tool as a separate process: pass
arguments as Unicode (Python's `subprocess` does), read standard output as UTF-8 bytes, and set `PONIA_DAT_DIR` to the
folder that holds the data files when they are not next to the program.

## L1: platform from the file name

```cpp
#include <poniaident/platform.h>

poniaident::PlatformIndex index;            // build once, keep for the life of the app
std::string err;
// Embedded resource (Qt example); load_binary("romset_to_sourcefile.pidx", err) does the same from a file.
QFile f(":/romset_to_sourcefile.pidx");
if (!f.open(QIODevice::ReadOnly) ||
    !index.load_binary_memory(f.readAll().constData(), static_cast<std::size_t>(f.size()), err)) {
    /* no index: skip L1 and keep what the front end does today */
}

const poniaident::Platform& p = index.classify("/storage/roms/arcade/sf2ce.zip");
// p.known      false -> romset not in the index (mostly hacks and bootlegs MAME does not list)
// p.bucket     cps1 | cps2 | cps3 | neogeo | pgm | pgm2 | arcade | device | unknown
// p.system     hardware family in the L2 vocabulary ("cps1", "sega-system16"; the driver stem otherwise)
// p.platform   driver folder and file ("capcom/cps1"); p.coarse = the driver says little (misc, devices)
// p.cores      cores to try, best first: {"mamearcade", "fbneo", "mame2003_plus", "mame2010"} for most boards,
//              FBNeo first for cps1/cps2/neogeo/pgm, a driver rule where one exists (p.core_rule)

for (const poniaident::Dependency& d : index.dependencies("/storage/roms/MAME SPO/primglex.zip")) {
    // d.name "namcoc76", d.kind "device": find namcoc76.zip / .7z before launching (see below)
}
```

**Dependencies: the other romsets a game needs.** A game that is complete on its own can still refuse to start
because a set it relies on is elsewhere: `primglex` needs the device set `namcoc76`, `mslug` the bios `neogeo`, a split
clone its parent. Collections sorted by genre keep such a set in one folder only. `dependencies(name)` answers from the
name alone, parents first, then bioses, then devices:

| kind | from the dat | example |
|---|---|---|
| `parent` | `cloneof` | `wofa` → `wof` |
| `bios` | further up the `romof` chain | `mslug` → `neogeo` |
| `device` | `device_ref` to a device whose roms are a zip of their own, from a short reviewed list (`prototype/tools/dependency_devices.txt`) | `primglex` → `namcoc76`, `wofa` → `qsound_hle` |

Before launching, look for `<name>.zip` / `.7z` (file names only, no archive is opened): next to the game, in the bios
folder, then in the other folders of the same collection root one level down; cache that last listing per root. Make
what you find visible to the core the way the bios folder already is. When a dependency is nowhere, say so by name
("needs namcoc76") instead of a general "this version does not match".

How much a missing one matters is `dependency_needs(deps, nearby, identification)` (`<poniaident/dependencies.h>`),
the same rule the command line JSON uses: `nearby` is the sorted romset names of the archives you found (your own
search, bios folder included; `archives_near(archive)` is the command line's default: own folder plus the folders next
to it), `identification` the L2 answer or null. Each result has `found` and `needed`: `no` (found, or L2 saw the archive
complete as itself), `likely` (a bios that is nowhere: name it), `maybe` (a parent or device that is nowhere: name it
only when the game does not start). Pass `nearby_archives(archive)` (names with their files) instead of the names to
also get `found_at`, the file that was found, ready to hand to the core. With the L2 answer, a found dependency also
has `incomplete_for`: per core (the dat of a candidate), the files that core's dat lists for this dependency that
neither the archive nor the zip found holds (the zip's directory is read; nothing is unpacked). It is how "your
`pgm.zip` is the MAME one, fbneo wants `ddp3_bios.u37`" shows before a run. A dat lists every bios revision and a core
may use only some, so show it as a warning. Sound chips and cpu microcode with roms of their
own (ym2413 and the like) are left out on purpose: no collection has them as separate files.

**Preparing the core's system folder** (what PoniaMDM does for real runs; recommended for any front end):

1. The bios folder the user names comes first: put its files into the core's system folder (a hard link, else a copy).
2. Dependencies found next to the game (`found_at`) are added only when the system folder has no file of that name
   yet. Never let one replace a file from the user's bios folder: a collection's own `pgm.zip` is often an older or
   MAME-only one, and replacing the user's turns a game that ran into one that does not.
3. Before each batch, compare the bios folder with the last sync (paths, names, sizes, modification times); when it
   changed, empty the system folder's files and sync again, keeping the folders the cores made (settings, saves).

**Telling a missing file from a core's log**: the core names the file, then `missing_by` of the candidate whose dat
belongs to that core says whose it is.

| Core | Message |
|---|---|
| FBNeo | `[FBNeo] ROM at index N with name X and CRC 0xY is required` |
| MAME 2003-Plus | `[MAME 2003+] X NOT FOUND` (spacing varies) |
| mamearcade | `X NOT FOUND (tried in a b)`, `X WRONG CHECKSUMS:` |
| mame2010 | prints nothing when loading fails; `NOT FOUND (NO GOOD DUMP KNOWN)` is a warning, not a failure |

- `classify` returns a reference **owned by the index**. It stays valid while the index lives and is not reloaded; copy
  the `Platform` if you keep it longer. After loading, the index is read only: any number of threads may call
  `classify` at once.
- `p.cores` is a **starting order from platform rules, not a verification**. Drop the cores your build does not have,
  launch the first, and fall back to the next on failure (see "Turning answers into behavior").
- A damaged, foreign or unsorted `.pidx` is refused as a whole (`load_binary*` returns false, the index stays empty).
- Getting the file: `poniaident platform <any folder> --index dat/index/romset_to_sourcefile.tsv --write-index romset_to_sourcefile.pidx`
  (the dependency table `dat/index/romset_dependencies.tsv` next to it is picked up and packed in). Both `.tsv` files
  are tracked in this repository; the `.pidx` is a build product. It is format version 2 since dependencies were
  added (about 1.2 MB): **an engine older than this cannot read it**, so update the engine before shipping a new
  `.pidx`. A version 2 engine still reads version 1 files (no dependencies).
- FBNeo's own dependencies (its `romof` chain) can be built with `tools/build_dependency_index.py` from the FBNeo dat
  into a separate file and loaded on top with `load_dependencies_tsv` (CLI `--deps`). That file is never part of this
  repository; whether a product carries it is the product's decision (FBNeo's terms are non-commercial).
- Coverage: about 93% of a typical arcade collection. The rest comes back `unknown` (see `Migration.md` §7).

## L0: what the front end declares

```cpp
#include <poniaident/declaration.h>
#include <poniaident/layout.h>

switch (poniaident::detect_layout(root)) {
case poniaident::Layout::pegasus: {
    std::vector<poniaident::Declaration> out; poniaident::PegasusDeclareSummary sum; std::string err;
    poniaident::declare_pegasus(root, out, sum, err);
    // one entry per game file that names a core; check sum.complete and sum.problems: a true result can be partial
    break; }
case poniaident::Layout::emuelec: {
    poniaident::EmuelecTable table; std::string err;
    table.load_tsv("emuelec_systems.tsv", err);
    poniaident::EmuelecResult r;
    poniaident::declare_emuelec(root, table, r, err);
    // r.version_tag, r.confidence (medium = one release fits, low = several tie), r.declarations, r.problems
    break; }
default: break;   // a bare folder declares nothing: use L1 alone
}
// CLI: `declare <root> --json` answers every folder with "layout": "pegasus", "emuelec" or "bare" and exits 0;
// a bare folder has "declares": false and an empty "declarations" list. Only a path that is no folder fails.
```

Each `Declaration` carries `core` (may be empty), `candidates` (libretro cores, nominal default first), `source`
(`pegasus-game`, `pegasus-collection`, `gamelist`, `upstream@<tag>`, `folder-only`), `confidence` (`high`, `medium`,
`low`) and `ambiguous` (the definition starts a standalone emulator first while marking a libretro default, or the
reverse: no single answer).

- Pegasus: a game's own `launch` wins over its collection's. Year-versioned MAME cores keep their names
  (`mame2003`, `mame2010`, `mame2015`...); only `mame` itself means full MAME (`mamearcade`).
- EmuELEC: a ROM drive carries no system definition, so the release is guessed from the folder names. Folders no
  release knows are ignored. The fingerprint tells v4.3, v4.4 and v4.5 apart only as a tie (their system lists are the same).
- **Running on the EmuELEC device itself:** the real definition is at `/storage/.config/emulationstation/es_systems.cfg`
  and the user's choice in `es_settings.cfg`. They are stronger than any fingerprint; reading them is not implemented
  yet, so until then the fingerprint is the answer. The fingerprint table is meant for looking at someone else's drive.
- A per-game `<core>` in a `gamelist.xml` next to the roms is read (`high`). EmulationStation often keeps gamelists
  under `~/.emulationstation/gamelists/` instead; those are not looked at. `<path>` and `<core>` are decoded as XML
  (`&amp;`, numeric references, CDATA); a front end that matches gamelist paths itself decodes them with `xml_text()`
  (`declaration.h`) so both sides find the same game.

## Turning answers into behavior

**Which core first.** A `high` L0 declaration > a `medium` L0 core > L1 `cores` > nothing. When L0 is `ambiguous` or has
no core, take the first L1 core that is also in the L0 `candidates`.

**Fallback on failure** (this is the point of the ordered lists):

1. Launch with the first core. If the core refuses the game or shows nothing, try the next.
2. Remember, per ROM, which core worked and use it first next time. That record is the only honest "plays" signal.
3. If every option fails, say so; do not loop.

**Core ids** are the ones your core table already has: `fbneo`, `mame2003_plus`, `mame2010`, `mamearcade` (the current
MAME), plus whatever name a front end declared. `mamearcade` is left out only when full MAME is switched off.

**`x-system` in `metadata.ponia.txt`:** not settled yet. Three vocabularies exist (dat family `fbneo`/`mame`, hardware
family `cps2`/`neogeo`, L1 bucket `cps1`/`pgm2`); until one is chosen, write only what the source already states.

## L2: dat check (desktop tools)

This part is for PoniaMDM and other desktop tools, not for PoniaEmu.

```cpp
#include <poniaident/identify.h>

poniaident::Identifier ident;                       // build once, reuse
std::string err;
ident.load_pack("poniaident-arcade.pidb", err);     // or load_pack_memory / load_dat
ident.set_target(poniaident::Target::WindowsX64);   // the default is AndroidV7a: set it on every desktop build
                                                    // (CLI: --target windows-x64 / linux-x86_64 / linux-arm64 ...)
ident.set_use_full_mame(false);                     // default: never offer full MAME ("mamearcade")

poniaident::Identification r;
ident.identify(path, r, err);                       // check r.candidates.empty() before using candidates.front()
ident.scan_tree(root, all, errors, sink);           // a folder tree, folder by folder
```

- **`identify` on one file reads the whole folder it is in**: the parent and bios zips next to it are consulted, so every
  zip directory in that folder is read. Use `scan_folder` / `scan_tree` for many files, never `identify` in a loop.
- An empty zip (or one holding only folders) returns true with no candidates and an empty core choice.
- `err` is an English sentence for logs, not a message code: it is not meant to be translated.
- Threading: build and load on one thread, then `identify` / `scan_folder` / `scan_tree` are `const` and only read.
  Results (`Identification`) own all their strings and vectors and may be moved to another thread.
- Pack format 2 keeps which roms a dat marks as merged from a parent or bios (`merge="..."`); that is how the roms of a
  bios a dat names but does not describe (FBNeo's arcade dat has no `neogeo` or `pgm` set) are told from the game's
  own. Format 1 packs still load, without that mark: rebuild them for the right owners.
- The pack: `poniaident pack out.pidb --dat a.xml --dat b.xml`, or `prototype/tools/build_arcade_pack.py`, which records
  inputs and hashes in `dat/MANIFEST.json`. The arcade pack (MAME 0.289 + MAME 2003-Plus list, 56,395 sets) is 15.0 MB,
  loads in about 0.4 s with about 120 MB. It is versioned: an older engine refuses a newer pack, which means "no pack".
  It is a CC BY-SA 4.0 derivative: ship `PACK-LICENSE.md` and `ATTRIBUTION.md` with it. **No FBNeo data is in the pack.**
- Full MAME is off by default: a set only full MAME's list verifies gets `fbneo` as a blind first try (`guess`).
- `survey_collection` / `plan_collection` (`<poniaident/collection.h>`) answer a Pegasus collection game by game,
  trusting declared FBNeo cores and checking MAME-family ones against the pack. Only Pegasus; 7z is `unsupported`.
- Command line equivalent: `poniaident scan <folder> -r --pack poniaident.pidb --ndjson`.

What a candidate row carries (JSON names): `set`, `title`, `system`, `confidence`, `completeness`, `purity`, `matched`,
`identifying`, `expected`, `missing`, `needs`, `split_package` / `needs_parent`, `revised` / `changed`, `merged` /
`extras`, `alias` / `alias_exact`, `driver_status` / `baddump`, `crc_set_hash`. Each core option: `core`, `score`,
`completeness`, `verified`, `driver_status`, `available`, `first_download`, `guess`, `l3_verdict`, `l3_ok`,
`l3_fails`, `l3_scope`, `l3_targets`, `l3_other_target`.
Each archive: `archive_hash` and `l3_key`. `certain` and `probable` are answers; `weak` and `unknown` are not.

**With an L1 index at hand** (`--index`, or `romset_to_sourcefile.pidx` next to the program, as in the release
packages), every archive of `scan` / `identify` JSON also carries, so a desktop tool needs one call:

- `resolution`: the one answer from every layer, the same object `resolve` gives (`core`, `confidence`, `decided_by`,
  `layers`, `options` with what each layer said). L0 comes in with `--pegasus-root`; the build is `--target`, and
  `--no-full-mame` when it does not ship full MAME. **Take the core order from here**, not from `core_choice`:
  `core_choice` is L2 alone, which says whether the files are right, not which core starts them. Against 225 playable
  games, `core_choice` (full MAME on) put the right core first for 101; `resolution` for 209 without L3.
  `l2_prefers`: set when the first core's dat does not account for the archive and another core's dat does,
  completely. The first core stays first (L2 never reorders), that other core is moved to second place, the
  confidence is one step lower and a note (`resolve_l2_prefers`) says so: try it as soon as the first does not start.
- `is_bios` / `bundled_bios`: whether the archive as a whole is a bios package (the best candidate is a bios set and
  the archive carries its name, or the match is certain), or a game that holds bios files next to its own (best
  candidate a bios set, but neither). Only `is_bios` means "not a game": the `bios` of a candidate says only that the
  candidate is a bios set.
- `missing_by` (every candidate): each name of `missing` with the set it belongs to, `{name, owner, own, bios}`.
  `own: true` is a file of this set itself; otherwise `owner` is the parent or bios that defines the rom and whose zip
  did not supply it. Match the file names a core reports against it to tell a set that lacks its own files (`fails`)
  from a dependency that was not given (no run), as `METADATA.md` section 5 asks. `missing` only lists what is
  missing: a file the archive holds is not in either list. The owner is looked up in every loaded dat, and a rom the
  dat marks as merged belongs to the ancestor it names even when no dat describes that ancestor. L2 borrows only from
  zips in the archive's own folder, so what an archive is (its best candidate, its `l3_key`) does not change with
  what other folders hold.
- `dependencies`: the romsets the archive needs from the L1 table, `{name, kind, found, found_at, needed,
  incomplete_for}`. `incomplete_for`: `{core: [files]}`, see "L1: dependencies" above. `found`: a
  zip of that name is in the archive's folder or a folder next to it under the same root; `found_at` is that file (the
  one in the archive's own folder when there are several). `needed`: `no` (found, or L2
  matched the archive under its own name with nothing missing), `likely` (a bios that is nowhere: games without their
  bios do not start), `maybe` (a parent or device that is nowhere: most collections hold merged romsets that carry
  those files). Say `likely` plainly ("needs atarisy1"); keep `maybe` for when the game does not start. Against the
  same games this flagged both games that failed for a missing bios, with one false `likely` and five `maybe`.

## L3: real runs (made and published by this project)

The engine does not run cores. It names the content a run belongs to, and reads the results of runs this project made
itself on real hardware (`<poniaident/l3.h>`). There is no upload from users and no identity of any kind: the
results are a data file of this repository, like the L1 index.

- **Content key.** `l3_key_for(result)` (and `l3_key` in the JSON) is what a run is recorded under. A `certain` match
  uses `crc_set_hash`, the set as its dat defines it (`crc32-sorted-sha256-16@1`), so the same complete set shares a
  key however its zips are packed. Anything else uses `archive_hash`, what the archive holds
  (`crc32-archive-sorted-sha256-16@1`; folders, empty files and `.txt .nfo .md .dat .xml .json .ini .cfg` side files
  do not count). The key is always named after the **identified set**, never after the file name. An empty key
  (nothing identified, a bios, a set name outside `[a-z0-9_]`) means the run is not recorded. Looking up, both keys
  are tried (`find_exact`): the set hash, then the archive's own `archive_hash`. Either is this content's own runs
  (scope `exact`). A run whose set key would come from FBNeo's dat is published under the archive key instead, so
  the published results carry nothing derived from FBNeo data.
- **The file.** `dat/l3/l3_results.tsv`, columns `romset hash_algo hash core ok fails target core_build last_run
  source`, one line per batch, content and core. `ok` counts runs where the core started the game and ran it, `fails`
  the others. Lines of one `(romset, hash_algo, hash, core)` add up. Verdicts: every run started `high`, some
  `medium`, none `fails`; one run counts.
- **Builds.** A core built for one system does not always behave like the same core built for another, so the
  answer is for a build: the engine's `--target` (`Identifier::set_target`, `ResolveInput::target`). The runs of
  that build answer when there are any; when only other builds were run, the answer is flagged `l3_other_target`,
  is never better than `medium`, and `l3_targets` names the builds it comes from. Show that with the answer ("ran
  on android-v8a"). A line with no `target` counts for every build.
- **Rollup.** Built by the engine from the same lines: any content version of a set on a core, keyed `(romset,
  core)`. It answers where this content has no line (a dat update changed the key, or there is no L2 at all) and is
  never better than `medium`.
- **Adding runs.** Run the games (on Android: start the player directly for a fixed number of frames and read from
  its log which core ran and how far; a run counts as `ok` only when both are there), scan the same
  archives with `poniaident scan <folder> -r --json`, and write one CSV line per run (`file,core,result`). Then
  `prototype/tools/l3_add_runs.py dat/l3/l3_results.tsv scan.json runs.csv --source <batch> --target <build>`.
  A batch added again under the same name replaces itself. The first batch, `arcade-pegasus-mame`, holds 331 runs of
  230 MAME family romsets on an Android 64-bit box.
- **Using it.** `ident.load_l3("l3_results.tsv", err)` (CLI: `--l3`, or `l3_results.tsv` in `$PONIA_DAT_DIR` or next
  to the program; `--no-l3` loads none; the JSON names what was loaded in `l3_sources`). Each core option then carries
  `l3_verdict` / `l3_ok` / `l3_fails` / `l3_scope` (`exact` or `rollup`): a core every run started on goes first (note
  `l3_proven_on_core`), a core none did goes behind the others (`l3_fails_on_core`, `l3_fails_on_core_rollup`).
  `resolve_core` reads the same file for its L3 layer.
- **Licensing.** The results are facts this project measured: romset names, content hashes, core names and counts.
  They are under the same terms as the code, `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial` (see
  `Migration.md`). A content key is a name in the vocabulary of one dat, but the file carries no dat content.

## Messages and translation

Every explanation in an L2 answer is `{code, args}` (`reason` on a candidate, `reason_msg` and `notes` on `core_choice`)
with an English rendering next to it. Translate by `code`, fill `{0}`, `{1}` from `args`; unknown codes fall back to the
English text. `src/engine/messages.cpp` is the single list of codes and templates. L0 and L1 return data (ids, buckets,
core names), not sentences; their `problems` lists and every `err` string are English log text.

## Command line

| Command | Layer |
|---|---|
| `poniaident declare <root> [--table emuelec_systems.tsv] [--json]` | L0 |
| `poniaident platform <folder or archive> [--index file] [--write-index out.pidx] [--json]` | L1 |
| `poniaident identify <archive> [--pack file] [--json]` | L2 |
| `poniaident scan <folder> [-r] [--pack file] [--json \| --ndjson] [--all] [--system mame\|fbneo] [--full-mame]` | L2 |
| `poniaident plan <pegasus-root> [--pack file] [--json]` | L0 + L2 |
| `poniaident survey <root> [--json]` | layout only |
| `poniaident pack <out.pidb> --dat <file> ...` | builds an L2 pack |

`--target <name>` sets the build target for L2 core choice; `--l3 <file>` loads published L3 results for `identify`,
`scan` and `plan`. Data files (`poniaident.pidb`, `romset_to_sourcefile.pidx`, `emuelec_systems.tsv`,
`l3_results.tsv`) are looked for in `$PONIA_DAT_DIR`, then next to the program. `resolve`, `scan` and `identify` read the
`metadata.ponia.txt` next to each archive unless `--no-metadata` is given. `platform` walks the folder and every
folder below it.

## Not covered yet

- **Arcade only beyond L0.** The L1 index comes from MAME's machine list, the answer pack from arcade dats and the L3
  runs from arcade games: a console collection gets its declared core (L0) and nothing more, no content check and no
  core order.
- Built and tested by CI on Windows x64, Linux x86_64 and Linux arm64; Android builds are not verified.
- L0 does not read an EmuELEC device's own `es_systems.cfg` / `es_settings.cfg`, nor ES gamelists outside the rom folders.
- L1 has no record of which MAME version its index came from inside the `.pidx`; keep that next to the file.
- No result cache in the engine: cache by path, size and modification time on your side.
- Only zip archives for L2 (no 7z).
