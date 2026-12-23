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

- **License.** The engine and CLI are `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial`. PoniaEmu is GPL-3.0, and GPLv3 and
  AGPLv3 may be combined (AGPL section 13), so using the AGPL option is fine. Keep the SPDX headers.
- **One way only.** Code flows PoniaIdent -> PoniaEmu, never back. Do not copy PoniaEmu or Pegasus code into
  PoniaIdent, and do not vendor the engine into the PoniaEmu tree: a pull request that touches vendored engine files
  would leave those lines GPL-only. Depend on a **tagged release** instead (below).
- **Free tier = the built-in answer pack.** The front end matches against a pack it ships or builds; it does not need
  the user's own dats. Anything beyond that (user dats, cross-version inference, batch export) is outside this page.
- **No data in this repository.** There is no prebuilt pack here (see `NOTICE.md`); how PoniaEmu obtains one is
  below under "The answer pack".

## Two ways to call it

### A. Library (recommended)

No dependencies, C++17. Pin a tag (a commit hash until the first tag exists); do not copy sources:

```cmake
include(FetchContent)
FetchContent_Declare(poniaident
  GIT_REPOSITORY https://github.com/ponia2026/PoniaIdent.git
  GIT_TAG        <a released tag, or a commit hash until the first release>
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
ident.set_use_full_mame(false);                     // default: never offer full MAME ("mamearcade"), see below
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

### Full MAME is off by default

`set_use_full_mame(false)` (the default; `--full-mame` turns it on in the command line tool) keeps the full MAME core
out of every core list. The set is still identified from MAME's own list; only the core answer changes. A set that
only full MAME's list verifies gets `fbneo` as a blind first try (`guess`, message code `full_mame_off`), and
full MAME's own bios zips name no core. Turn it on only if the front end really offers that core. The default core for
the `mame` system is `mame2003_plus`, and 32-bit targets never get full MAME.

### Asking about a whole collection

When the user points the front end at a ROM root, ask two questions before scanning archives
(`#include <poniaident/collection.h>`):

```cpp
poniaident::Survey s; std::string err;
poniaident::survey_collection(root, s, err);
// s.layout: Layout::pegasus | emuelec | bare   (file fingerprints; Pegasus wins when both exist)
// s.folders: each first-level folder with FolderKind (infrastructure | arcade_dat | arcade_open |
//            other_system | unknown), a normalized system key and, for arcade_dat, the dat family
// s.pegasus: metadata files, games, games that declare a core, and a per-core count

if (s.layout == poniaident::Layout::pegasus) {
    poniaident::PlanSummary sum;
    poniaident::plan_collection(root, ident, [&](const poniaident::PlanEntry& e) {
        // e.how: declared | dat | missing | unsupported;  e.core: the core to try first
        // e.identified -> e.identification has the full answer (sets, confidence, ordered cores)
        return !cancelled; }, sum, err);
} else {
    ident.scan_tree(root, ...);   // EmuELEC and bare folders: no core is declared, the answer pack decides
}
```

How each case is answered:

| Collection | Where the core comes from | Dat used |
|---|---|---|
| Pegasus game declaring `fbneo` / `fba` / `fbalpha` | its own declaration, trusted | no |
| Pegasus game declaring a MAME core, or nothing | the answer pack | yes |
| Pegasus game declaring any other core | its declaration, only reported | no |
| EmuELEC (`gamelist.xml` has no core field) | the answer pack; the folder name only picks the system | yes |
| Bare folder | the answer pack | yes |

A game's own `launch` wins over its collection's. `arcade` folders say nothing about the core. `bios`, `bezels`,
`downloads` and the like are `infrastructure`: never scan them as a system. Folder names are weak hints: `sgfx` and
`supergrafx` are one system, `nesh` is a variant of `nes`.

Not done yet: playlist-count completeness for declared FBNeo games, 7z archives (reported as `unsupported`), and
`(collection, relative path)` as the identity of a game (`PlanEntry` carries both fields, so the front end can key on
them today).

### B. Process

`poniaident scan <folder> -r --pack poniaident.pidb --ndjson` writes one JSON object per line as it goes:
`header`, then `archive` lines followed by a `folder` line per folder, `skipped` for unreadable ones, and a final
`summary`. Kill the process to cancel. Use this when you do not want to link C++ (the PoniaMDM route), or for a first
experiment. On Android it means shipping an extra executable, which is why the library is preferred there.

## The answer pack

`poniaident pack out.pidb --dat a.xml --dat b.xml` compiles dats once into a compact file (facts only: set name,
parent, rating, title, rom file names, sizes and crc32). The arcade pack (MAME 0.289 and mame2003-plus: 56,395 sets)
is a 15.0 MB file, a few MB compressed, that loads in about 0.4 s with about 120 MB; the answers are byte for byte what
the dats give. A damaged or foreign file is refused, never half read, and the format is versioned.

**Ship the pack inside the application.** It is built by us, not by the user: no download, no network, nothing to
wait for. The front end embeds the file (a Qt resource is compressed by `rcc`, so the installer grows by about
3 MB) and loads it from memory:

```cpp
#include <poniaident/identify.h>
// at start, once, off the UI thread:
QFile f(":/poniaident-arcade.pidb");
if (f.open(QIODevice::ReadOnly)) {
    const QByteArray bytes = f.readAll();                  // or QResource data() for a mapped view
    std::string err;
    if (!ident.load_pack_memory(bytes.constData(), static_cast<std::size_t>(bytes.size()), err)) {
        /* log err and carry on without identification: the pack is an enhancement, not a dependency */
    }
}
```

`load_pack_memory` only reads the buffer during the call, so free it right after. `load_pack(path)` does the same
from a file, for a pack the user or an updater put on disk.

**Where the file comes from.** `prototype/tools/build_arcade_pack.py` builds it from the three lists and writes what went
in (file names, sizes, sha256, set counts) and the pack's own sha256 into `dat/MANIFEST.json`. The pack is **not in
git**: this repository tracks only that manifest. Take the file from the maintainers (for the current build:
`dat/poniaident-arcade.pidb`, sha256 in the manifest), check the hash, and commit it to the front end's resources. A new
pack only changes when the dats or the format do; pin it by hash like any other binary dependency.

Sources and terms: the pack is built from MAME's own `-listxml` output (0.289, GPL-2.0-or-later) and from the MAME 2003-Plus
list published in `libretro/libretro-database` (`metadat/mame/`, CC BY-SA 4.0) and with the mame2003-plus core. The pack
is offered under CC BY-SA 4.0: ship `PACK-LICENSE.md` and `ATTRIBUTION.md` with it. **No FBNeo data is in the pack**: its license is non-commercial. A user who runs the FBNeo core
can still load FBNeo's own dat on their machine with `--dat` / `load_dat`. The pack contains only facts read from them (names,
titles, sizes, crc32 values), no ROM data and no dat file. Credit the sources in the front end's about/credits page, and
treat the licensing of redistributing the pack as open until it has been checked (see `NOTICE.md`).

Behavior when there is no pack (a damaged resource, a build without it): skip identification and keep what the front
end does today; nothing else in the engine depends on it. Dats can still be loaded directly with `load_dat` (they are
the input of the pack, and the route for users who bring their own).

Dat version matters: a pack built from today's MAME describes today's romsets, not a collection made for 0.139. This
pack is built from today's MAME and the MAME 2003-Plus list. FBNeo romsets are mostly the same files
as MAME's, so they are recognised too; only FBNeo's own hacks and bootlegs are not.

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
| load the arcade pack (MAME 0.289 + MAME 2003-Plus list, 56,395 sets, 15.0 MB file) | ~0.4 s | ~120 MB |
| scan 2,842 archives | ~9 s | small |

On a 2 GB box, load the pack only when a scan or an unknown file needs it and free it afterwards; keep the results.
A flatter, memory-mapped loader is planned and would shrink the memory to about the file size.

## Not covered yet

- Only zip archives (no 7z); only built and tested on Linux so far (Windows and Android builds are not verified).
- No result cache in the engine: cache by path, size and modification time on your side.
- "Complete" is not "plays": real play results have to come from your own launch records.
- Hacks and homebrew no public dat describes are reported as weak or unknown, never as a different game.
