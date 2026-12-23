# Integrating PoniaIdent (for PoniaEmu and other front ends)

This is the one page a front end needs: what PoniaIdent gives you, how to call it, how to turn its answers into
behavior, and where the boundaries are. Everything below was run, not just written; the version is 1.0.0-rc1.

## What you get

For every archive: which set it is, how sure the engine is, what is missing and which zip holds it, the dat's title for
the set, and an **ordered list of up to three cores** to try, each marked as backed by a dat or a blind fallback.
The engine reads only zip directories (name, size, crc32), unpacks nothing, needs no network, and ships no dat, ROM or
core.

| Use | Call | Notes |
|---|---|---|
| One file, when the user opens it | `identify` | the parent and bios zips next to it are consulted |
| A whole ROM folder, when the user sets it up | `scan` (`scan_tree` for subfolders) | one folder at a time, results stream per folder |

## Boundaries (please keep them)

- **License.** The engine and CLI are `GPL-3.0-or-later OR LicenseRef-Ponia-Commercial`. PoniaEmu is GPL-3.0, so using
  the GPL option is fine. Keep the SPDX headers.
- **One way only.** Code flows PoniaIdent -> PoniaEmu, never back. Do not copy PoniaEmu or Pegasus code into
  PoniaIdent, and do not vendor the engine into the PoniaEmu tree: a pull request that touches vendored engine files
  would leave those lines GPL-only. Depend on a **tagged release** instead (below).
- **Free tier = the built-in answer pack.** The front end matches against a pack it ships or builds; it does not need
  the user's own dats. Anything beyond that (user dats, cross-version inference, batch export) is outside this page.
- **No data in this repository.** There is no prebuilt pack here (see `NOTICE.md`); how PoniaEmu obtains one is
  below under "The answer pack".

## Two ways to call it

### A. Library (recommended)

No dependencies, C++17. Pin a tag; do not copy sources:

```cmake
include(FetchContent)
FetchContent_Declare(poniaident
  GIT_REPOSITORY https://github.com/ponia2026/PoniaIdent.git
  GIT_TAG        v1.0.0-rc1
  SOURCE_SUBDIR  prototype)
FetchContent_MakeAvailable(poniaident)
target_link_libraries(poniaemu PRIVATE poniaident)   # headers: <poniaident/identify.h> ...
```

```cpp
#include <poniaident/identify.h>
#include <poniaident/messages.h>

poniaident::Identifier ident;                 // build once, reuse
std::string err;
if (!ident.load_pack("poniaident.pidb", err)) { /* the pack is missing or damaged: say so, do not guess */ }
ident.set_target(poniaident::Target::LinuxArm64);   // the build target decides which cores exist
// ident.set_system("mame");                        // optional: the platform folder says MAME or FBNeo

poniaident::Identification r;
if (ident.identify(path, r, err)) {
    const auto& best = r.candidates.front();        // may be empty: check r.candidates.empty() first
    // best.set, best.title, best.confidence, r.core_choice.options (ordered), r.core_choice.reason_msg ...
}

// A folder tree, folder by folder (return false from the sink to stop):
std::vector<poniaident::Identification> all; std::vector<std::string> errors;
ident.scan_tree(root, all, errors,
                [&](const std::string& folder, const std::vector<poniaident::Identification>& done) {
                    /* update the progress UI */ return !cancelled; });
```

Threading: build and load on one thread, then `identify` / `scan_folder` / `scan_tree` are `const` and only read, so
they can run on a worker thread. Do not call `load_*` / `set_*` while a scan runs. Run it off the UI thread: a folder of
about 2,800 archives took 9 seconds in our test.

### B. Process

`poniaident scan <folder> -r --pack poniaident.pidb --ndjson` writes one JSON object per line as it goes:
`header`, then `archive` lines followed by a `folder` line per folder, `skipped` for unreadable ones, and a final
`summary`. Kill the process to cancel. Use this when you do not want to link C++ (the PoniaMDM route), or for a first
experiment. On Android it means shipping an extra executable, which is why the library is preferred there.

## The answer pack

`poniaident pack out.pidb --dat a.xml --dat b.xml` compiles dats once into a compact file (facts only: set name,
parent, rating, title, rom file names, sizes and crc32). The three common arcade dats (FBNeo, mame2010,
mame2003-plus: 24,129 sets) become a 9.6 MB file, about 2.7 MB compressed, that loads in 0.25 s with about 80 MB, and
the answers are byte for byte what the dats give. A damaged or foreign file is refused, never half read.

**Where the pack comes from: build it on the user's machine, from dats downloaded there.** Nothing is shipped. This
repository holds no dat and no pack (it tracks only `dat/MANIFEST.json`; any dats next to a checkout are local and
git-ignored), and the dats keep their own terms (MAME and FBNeo are non-commercial), so a front end fetches them the
way it already fetches cores on first use, and compiles them once:

| File (upstream URL) | Size | Gives |
|---|---|---|
| `https://raw.githubusercontent.com/libretro/FBNeo/<commit>/dats/FinalBurn%20Neo%20(ClrMame%20Pro%20XML,%20Arcade%20only).dat` | 15.4 MB | fbneo |
| same folder, `...Neogeo%20only).dat` | 2.9 MB | fbneo (Neo Geo) |
| `https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/mame/MAME%202010%20XML.xml` | 43.4 MB | mame2010 |
| same folder, `MAME%202003-Plus%20XML.xml` | 20.1 MB | mame2003_plus |

About 82 MB, once. Pin the FBNeo `<commit>` (the dats move with the core) and record the URLs and versions you used.
The core name of each source comes from the **file name**, so keep `FinalBurn Neo`, `MAME 2010` and `MAME 2003-Plus`
in the names you save (or pass your own names containing `fbneo`, `mame2010`, `mame2003-plus`). The FBNeo arcade dat
and the MAME 2010 xml are the same size, byte for byte, as the files our numbers were measured on; the 2003-Plus file
is an older snapshot of that core's list (4,858 sets) than the one used in the measurements, so a few newer sets in
that core are not recognized. The libretro-database repository is CC BY-SA 4.0: one more reason to download on the
user's machine instead of redistributing.

```cpp
#include <poniaident/pack.h>
// after the downloads, off the UI thread:
std::size_t sets = 0; std::string err;
bool ok = poniaident::build_pack({fbneo_arcade, fbneo_neogeo, mame2010_xml, mame2003plus_xml},
                                 data_dir + "/poniaident.pidb", sets, err);   // ~10 MB, about a second
// then, at every start:
if (file_exists(pack)) ident.load_pack(pack, err);      // no pack -> no identification, nothing else changes
```

Behavior when there is no pack: skip identification and keep what the front end does today. The pack is optional; the
rest of the engine does not depend on it being there. Rebuild it when the user updates the data or the pack format
version changes (`load_pack` refuses a file it does not understand). A download that fails leaves the previous pack in
place.

The format is versioned; a reader that does not know a version refuses it.

Dat version matters: a pack built from today's MAME describes today's romsets, not a collection made for 0.139.
Include the dats that match the collections your users really have.

## Turning answers into behavior

**Cores.** The ids the engine uses are the ones your core table already has: `fbneo`, `mame2003_plus`, `mame2010`,
`mamearcade` (a dat named `mame` means the current MAME). `r.core_choice.options` is the order to try. An option with
`guess:true` is a blind fallback no dat vouches for: try it last, and do not call it verified. `core_choice.verified`
means the winner's own dat accounts for the whole romset. 32-bit targets never get `mamearcade`.

**Fallback on failure** (this is the point of the ordered list):

1. Launch with `options[0]`. If the core refuses the game or shows nothing, try `options[1]`, then `options[2]`.
2. Remember, per ROM, which core worked and use it first next time. That record is also the only honest "plays"
   signal; "complete" in the engine means the files match a dat, not that a core was run on them.
3. If every option fails, say so and show the engine's `reason`; do not loop.

**Confidence.** `certain` and `probable` are answers; `weak` and `unknown` are not. Write `x-system` into
`metadata.ponia.txt` only for `certain` / `probable`, with this priority: an `x-system` the source already states >
the engine's answer > the folder name > nothing. The system is the dat family of the winning candidate
(`fbneo` or `mame`). The engine decides per file, which beats guessing one system per folder when MAME and FBNeo sets
are mixed in it.

**What else is in a row** (`candidates[0]`, JSON field names): `set`, `title`, `confidence`, `completeness`, `purity`,
`missing`, `needs` (which zips to add: `[{"set","missing","bios"}]`), `split_package` / `needs_parent` (a package that
holds only what differs from its parent; it cannot run until the parent zip is there), `revised` / `changed` (the name
is a set but some files differ: a translation or patch, the core may refuse it), `merged` / `extras` (a complete set
plus clone files), `alias` / `alias_exact` (the name is no set in the dat; exact means the content is a renamed copy),
`driver_status` / `baddump` (the dat's own rating of the set).

## Messages and translation

The engine never says a sentence in a human language. Every explanation is `{code, args}` (`reason` on a candidate,
`reason_msg` and `notes` on `core_choice`) with an English rendering next to it. Translate by `code`, fill `{0}`, `{1}`
from `args`. Codes are never reused for another meaning; unknown codes should fall back to the English text.

| Code | Args |
|---|---|
| `matches_dat`, `matches_dat_completely` | dat core |
| `close_match` | dat core, matched, expected |
| `partial_match` | matched, expected, dat core |
| `diff_pack_needs_parent` | matched, expected |
| `renamed_copy` | dat core |
| `revision_of_set` | set, changed files, core |
| `bios_not_a_game` | none |
| `inferred_from_folder` | matched, total, core |
| `core_not_in_app` | none |
| notes: `revision_may_be_rejected`, `rated_preliminary` (core), `rated_imperfect` (core), `known_bad_dump`, `other_system`, `core_first_download`, `default_core_differs` (system, default core, this core), `inferred_may_be_unknown` | as listed |
| candidate reasons: `matched_dat_driver`, `matched_dat_driver_from`, `matched_dat_family`, `matched_dat_no_driver`, `name_relation_only`, `alias_identical`, `alias_closest`, `other_dat_family`, `name_but_few_files`, `revision_candidate` | see `messages.cpp` |

`src/engine/messages.cpp` is the single list of codes and their English templates.

## Cost

Measured on a small Linux VM, no optimization work yet:

| | time | memory |
|---|---|---|
| load the 3-dat arcade pack | 0.25 s | ~80 MB |
| load FBNeo x2 + MAME 0.289 as a pack (60,340 sets, 17 MB file) | ~0.4 s | ~150 MB |
| scan 2,842 archives | ~9 s | small |

On a 2 GB box, load the pack only when a scan or an unknown file needs it and free it afterwards; keep the results.
A flatter, memory-mapped loader is planned and would shrink the memory to about the file size.

## Not covered yet

- Only zip archives (no 7z); only built and tested on Linux so far (Windows and Android builds are not verified).
- No result cache in the engine: cache by path, size and modification time on your side.
- "Complete" is not "plays": real play results have to come from your own launch records.
- Hacks and homebrew no public dat describes are reported as weak or unknown, never as a different game.
