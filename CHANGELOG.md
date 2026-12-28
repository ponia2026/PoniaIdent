# Changelog

## Unreleased

- `dat/l3/l3_results.tsv`: batch `mdm-20261228-more`, 4 runs that started (fbneo 2, mame2003_plus 2) that the earlier
  PoniaMDM batches do not have; sets FBNeo's dat identified are keyed by the archive's own content.

## 1.0.0

The first release. What changed since the last candidate:

- `dat/l3/l3_results.tsv`: batch `mdm-20261228-emuelec`, 104 runs that started (fbneo 92, mamearcade 9,
  mame2003_plus 3) on an EmuELEC arcade folder, PoniaMDM on Windows x64 with an FBNeo bios set. Sets FBNeo's dat
  identified (55) are keyed by the archive's own content. Failed runs are not included.

## 1.0.0-rc12

- L3 lookups try the archive's own content too (`find_exact`): runs recorded under `crc32-archive-…` count as this
  content's own runs (scope `exact`, up to `high`) even when the archive is identified completely and its key is the
  dat's set hash.
- `dat/l3/l3_results.tsv`: batch `mdm-20261228`, 1,468 runs that started (fbneo 1,263, mamearcade 124,
  mame2003_plus 81) made by PoniaMDM on Windows x64 with an FBNeo bios set, 1,430 lines. Sets FBNeo's dat identified
  are keyed by the archive's own content, so no key is derived from FBNeo data. Failed runs of that batch are not
  included (some failed for bios files that did not match the core).

## 1.0.0-rc11

- Bios roms a dat names but does not describe are the bios', not the game's. FBNeo's arcade dat lists Neo Geo and
  PGM games with `romof="neogeo"` / `"pgm"` and the bios files merged into the game, without a `neogeo` or `pgm` set:
  `missing_by` reported those files as the game's own (`own: true`), which a front end following METADATA.md
  section 5 would record as the core failing the game. Now the owner is looked up in every loaded dat, a rom marked
  `merge` belongs to the ancestor it names, and an ancestor's zip is tried by name even when no dat describes it.
- Answer pack format 2: every rom keeps its `merge` mark. Format 1 packs still load, without it; rebuild them.
- `dependencies[].incomplete_for` (`DependencyNeed::incomplete_for`): for a dependency that was found, per core the
  files that core's dat lists for it that neither the archive nor the zip found holds. It reads the found zip's
  directory, also in another folder.
- L2 borrows from zips in the archive's own folder only, so what an archive is does not depend on other folders.
- Some sets now resolve to another dat's candidate (a set whose bios that dat does not describe is complete once the
  bios zip is used); their `l3_key` changed. `dat/l3/l3_results.tsv` is re-keyed from the same 331 runs.
- `METADATA.md` section 5: a dependency that was supplied but is short for the core (`incomplete_for`) counts as not
  supplied: no run.
- `INTEGRATION.md`: how to prepare a core's system folder, and the missing-file messages of each core.

## 1.0.0-rc10

- `missing_by` on every candidate (`Candidate::MissingRom`, JSON): each missing rom with the set it belongs to (this
  set itself, or the parent / bios that defines it), so a core's "file X is missing" can be told apart: the set's own
  files, or a dependency that was not given.
- `is_bios` / `bundled_bios` on every archive (`Identification`, JSON): a game packed with its bios files matches a
  bios set best, but it is not a bios package. `is_bios` needs the archive name to match the bios set or the match to
  be certain; otherwise the archive is `bundled_bios` and is treated as a game (a folder hint may name its core).
- `dependencies[].found_at` (`DependencyNeed::found_at`): the file that was found. `nearby_archives()` lists the
  archives near one with their files; `dependency_needs()` takes either list.
- `resolution.l2_prefers` (`Resolution::l2_prefers`): when the first core's dat does not account for the archive and
  another core's dat does completely, the first core stays first, the other moves to second place, the confidence is
  one step lower and note `resolve_l2_prefers` explains it. Never set when a real run backs the first core.
- `METADATA.md` section 5: a run lasts at least 30 frames and has no upper limit; the conditions for `ok`, `fails`
  and no run are spelled out. Missing files of the set itself are `fails` (L3 is keyed by content and should learn
  that a core describes the set differently); missing files of a parent, bios or device the program did not supply
  are no run.
- `runs.csv` of `l3_add_runs.py` takes optional `frames` (an `ok` under 30 frames is refused) and `reason` columns.

## 1.0.0-rc9

- gamelist.xml: `<path>` and `<core>` are decoded as XML (named entities, numeric references, CDATA). A game whose
  path holds `&` was missed before and lost its own `<core>`. `xml_text()` (`declaration.h`) is the decoder, for
  front ends that match gamelist paths themselves.
- The command line reads the `metadata.ponia.txt` in each archive's folder (`resolve`, and the `resolution` of
  `scan` / `identify`): `x-core` / `x-core-default` are L0, `x-core-tested` is L3 for that game. `--no-metadata`
  turns it off. A choice for the game wins over a `--pegasus-root` declaration; a default only fills in.
- `METADATA.md` section 5: what counts as an `ok` run, a `fails` run, and what is not written at all; the same rule
  for `x-core-tested` and for `dat/l3/l3_results.tsv`. A writer keeps one line per core and build (the latest).
- `metadata.h`: `read_metadata()` parses a whole file, `metadata_cores(file)` gives every game's evidence,
  `may_rewrite()` applies the ownership rule, `merge_tested()` writes runs in and keeps everyone else's lines.
- `dependencies.h`: `dependency_needs()` (`found`, `needed` no / likely / maybe) and `archives_near()` move from the
  command line into the library, so a front end gets the same answer as the JSON.
- `build_target()` (`core_choice.h`): the target name of the build being compiled.

## 1.0.0-rc8

- `METADATA.md`: PoniaIdent now defines the core fields of the Ponia metadata file for every program that writes
  or reads them. `x-core` is a core chosen for this game, `x-core-default` the collection's or system's default
  (with its source), `x-core-tested` this game's real runs, one per line (`<core> <target> ok|fails [<date>]`). A
  second header line, `# generator: <app> <version> [<mode>]`, names the writer; a program rewrites only its own
  files and in others only adds runs or a confirmed core. A file without a generator line has its `x-core` read as
  a default.
- `poniaident/metadata.h`: `metadata_cores()` turns those fields into `resolve_core` input; `find_generator()` /
  `generator_line()` read and write the generator line; `tested_line()` writes a run.
- `ResolveInput::tested` (`TestedCore`): L3 for one game, read for the build like the results file (runs on other
  builds only are flagged and never `high`); for a core it covers, the results file is not read. Scope `game`.
  `x-core` of a metadata file is pinned like a game-level Pegasus launch (source `metadata-game`).
- No rule keeps full MAME off 32-bit builds any more: `resolve_core`, the fallbacks and the system defaults treat
  every build alike. Full MAME is left out only when the front end does not ship it (`allow_full_mame`,
  `use_full_mame`); `append_fallbacks` takes `use_full_mame`. How it runs on a build is that build's L3.
- `METADATA.md` is in every release package.

## 1.0.0-rc7

- Linux packages: `poniaident-<version>-linux-x86_64.tar.gz` and `poniaident-<version>-linux-arm64.tar.gz`, fully
  static executables built and tested by CI, next to the Windows package on every release.
- Every package (Windows too) now carries the data files that may be shipped: the L1 index as
  `romset_to_sourcefile.pidx` with its dependency table, `emuelec_systems.tsv` and `l3_results.tsv`. The program finds
  them next to itself, so `platform`, `declare` and `resolve --max-layer 1` work as unpacked.
- With an L1 index at hand, `scan` / `identify` JSON gives every archive a `resolution` (the same answer as
  `resolve`, L0 with `--pegasus-root`) and its `dependencies` from the L1 table with `found` and `needed`
  (`no` / `likely` for a bios that is nowhere / `maybe` for a parent or device that is nowhere), so a desktop tool
  takes the core order and the "needs this zip" hints from one call.
- L3 answers per build: `find(..., target)`, `apply_l3(..., target)` and `resolve_core` use the runs of the build
  asked for; runs on other builds only are flagged (`other_target`, `l3_other_target`), named (`targets`,
  `l3_targets`) and never better than `medium`.
- L3 is real runs this project makes and publishes itself, no longer data uploaded by users. The results are a
  tracked data file, `dat/l3/l3_results.tsv` (`romset hash_algo hash core ok fails target core_build last_run
  source`), under the same terms as the code. Verdicts come from the counts: every run started `high`, some `medium`,
  none `fails`; there is no threshold of people or machines. The rollup (any content version of a set on a core) is
  built from the same file; `l3_results_rollup.tsv`, `load_l3_rollup` and `--l3-rollup` are gone.
- Core options carry `l3_ok` and `l3_fails` instead of `l3_users` and `l3_installs`; `L3Verdict` carries `ok` and
  `fails` instead of `users`, `installs` and `ok_ratio`. Files of the former aggregate layout are not read.
- `tools/l3_add_runs.py` adds a batch of runs (a CSV of file, core, result plus a scan of the same archives) to the
  results file; a batch added again under its name replaces itself. The first batch holds 331 runs of 230 MAME family
  romsets on an Android 64-bit box.
- Removed with the upload design: `schema/` (report and export formats), the reference sampler, the export puller,
  the private archive and the aggregator (`tools/l3_client_reference.py`, `l3_pull.py`, `l3_archive.py`,
  `l3_aggregate.py`, `l3_contract.py`), and every user, install and consent field.

## 1.0.0-rc6

- `resolve_core` (`poniaident/resolve.h`) and `poniaident resolve`: one answer to "which core runs this ROM" from L0
  to L3, each later layer outweighing the earlier ones, with a confidence, the layer that decided and the answer at
  every depth. The front end chooses how deep to go (`max_layer`). A game-level declaration is only replaced by a
  failure of that content; a collection default by any layer with evidence. L2 does not reorder the cores (a dat
  match says the files are right, not that the core starts them); it raises the confidence and breaks ties.
- L1 core order: full MAME (`mamearcade`) is listed for every board on 64-bit builds and goes first on most arcade
  boards; FBNeo stays first for cps1/cps2/cps3/neogeo/pgm. Driver rules (`Platform::core_rule`) give a board its own
  order where real runs show it: Sega ST-V starts with `mame2003_plus`.
- L3 moves a core real runs prove (`high`) to the front, not only failing cores to the back (note `l3_proven_on_core`).

## 1.0.0-rc5

- L1 dependencies: `PlatformIndex::dependencies(name)` names the other romsets a romset needs to start (parent,
  bios, device: `primglex` -> `namcoc76`, `mslug` -> `neogeo`), from the name alone, so a front end can find a set kept
  in another folder before launching. The table (`dat/index/romset_dependencies.tsv`, 31,944 lines from MAME 0.289,
  built by `tools/build_dependency_index.py`) keeps only devices from a reviewed list, so sound chips and cpu microcode
  add no noise. It is packed into the `.pidx`, now format version 2 (about 1.2 MB); version 1 files are still read,
  but an older engine cannot read version 2. CLI: `platform` shows and outputs dependencies; `--deps` loads more.
- L3 without R2: `schema/l3-export-v1.json` and `schema/README.md` define the raw export the ingest side serves
  (`GET /v1/export?day=`) and its withdrawal list (`GET /v1/revoked`). `tools/l3_pull.py` pulls them,
  `tools/l3_archive.py` keeps a private month by month archive in step with them (recent days follow the server,
  withdrawals reach old reports, twelve month retention), and `tools/l3_aggregate.py` reads export files. The daily
  schedule and the archive live in the private repository `ponia2026/PoniaIdentL3`; this repository keeps the code.

## 1.0.0-rc4

- Windows: `poniaident.exe` (x64, static runtime) is built and tested by CI and attached to the release as
  `poniaident-<version>-windows-x64.zip`. Every executable runs with the UTF-8 code page (an embedded manifest,
  Windows 10 1903 or later), so collections in folders and files named outside ASCII are read and reported correctly;
  `tests/unicode_path_test.cpp` and `tests/cli_unicode_check.py` check it on Linux and Windows.
- `--target windows-x64` (`Target::WindowsX64`), following the 64-bit rules; `--target` is in the usage text.
- `declare` on a folder with no front end definition answers `"layout": "bare"` with no declaration and exits 0;
  only a path that is no folder fails.
- L2 answers name their content: `crc_set_hash` on every candidate (the set as its dat defines it) and `archive_hash`
  on every archive (what the zip holds, without folders, empty files and text side files), each with its algorithm
  name. `l3_key` in the JSON says which one an L3 report belongs under; it is always named after the identified set,
  never after the file, and is empty when the run must not be reported.
- L3 (`poniaident/l3.h`): `load_l3` / `--l3` read the published `l3_results.tsv` by column name; core options carry
  `l3_verdict`, `l3_users` and `l3_installs`, and a core the content is reported to fail on is tried after the others
  (note `l3_fails_on_core`). Results from samplers that could not read their core binary are never `high`.
- `schema/l3-report-v1.json`, the report format; `tools/l3_client_reference.py`, a reference sampler with a shared
  `identity.json` (`user_id`, `user_token`) that records locally and exports batches (no network);
  `tools/l3_aggregate.py`, which builds `l3_results.tsv` and its manifest with one vote per person and a threshold of
  3 users and 3 installs.
- Data files are found through `PONIA_DAT_DIR` first. `dat/README.md` lists every data file and how to get it;
  `licenses/` holds MAME's license statement, the GPL-2.0 text and FBNeo's license, verbatim.
- Published L3 key is `(romset, crc_set_hash, hash_algo, core)`: the core binary left the key (each rebuild alone never
  reached the threshold) and became the `builds` and `trusted` columns; untrusted rows are never `high`. Merged lines
  take the largest `installs`, like `users`.
- `l3_results_rollup.tsv` (`--l3-rollup`, `load_l3_rollup`): every content version of a set on a core, used only where
  the exact results have no line, never better than `medium`; options carry `l3_scope` and a rollup `fails` reorders
  with the note `l3_fails_on_core_rollup`. `--no-l3` loads no L3 file; the JSON lists what was loaded in `l3_sources`.
- Aggregator quarantine needs a burst (same second, or one result throughout within 10 minutes), so many ok runs over
  days count normally. The shared rules moved to `tools/l3_contract.py`.
- Reference sampler: a split export can no longer overwrite itself or lose reports (`--out` must end with `.json.gz`,
  existing files need `--force`, a report counts as exported only once its file is on disk); one run belongs to one
  archive (`--archive`); device specs (`--device-*`) leave only with device consent; `--reset-install` and
  `--reset-identity` are separate, and a replaced identity is kept for withdrawal. `tests/test_l3_tools.py` covers both
  tools.

## 1.0.0-rc3

- Four layers: L0 (front end declaration), L1 (platform from the file name), L2 (dat check of the content), L3 (a real
  run, not in the engine). Front ends such as PoniaEmu use L0 and L1 only; `INTEGRATION.md` is rewritten around that.
- L1, `poniaident/platform.h` and `platform <folder>`: romset name -> MAME driver file -> bucket, hardware family and an
  ordered list of cores to try, without opening any archive. The index (`dat/index/romset_to_sourcefile.tsv`, 50,368
  romsets from MAME 0.289) converts to a 0.96 MB binary `.pidx` that loads in about 5 ms (`--write-index`). Damaged,
  foreign or unsorted files are refused; MAME device definitions get their own `device` bucket.
- L0, `poniaident/declaration.h` and `declare <root>`: Pegasus launch lines and per-game `<core>` in `gamelist.xml`
  (high confidence), and for an EmuELEC drive a release fingerprint over the folder names (v3.9 to v4.8, medium; low
  when releases tie) with candidate cores, nominal default and an ambiguity flag. Unreadable files and interrupted
  walks are reported, not dropped.
- A Pegasus `launch` naming `mame2003`, `mame2015` or `mame2016` keeps that core instead of being read as full MAME.
- `Migration.md`: provenance and licensing of the shipped data files.
- Mapping a driver file to its hardware family is a hash lookup instead of a linear search.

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

First release candidate:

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
