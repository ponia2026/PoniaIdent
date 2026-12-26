# Ponia metadata: the core fields

This is the definition of how a Ponia metadata file says which core runs a game. PoniaIdent owns it
because these fields are the input of its layers (`resolve_core`); every program that writes or reads
them (PoniaMDM, PoniaEmu, others) follows this file and does not keep a copy of its own. The C++
reader is `poniaident/metadata.h`.

## 1. The file

`metadata.ponia.txt`, one per platform folder, in the Pegasus metadata syntax (`key: value`, a value
continued on the following indented lines, `#` comment lines, a collection block first, then one block
per game). Fields other than the ones below are Pegasus fields or a writer's own `x-` fields; a
reader ignores `x-` keys it does not know.

The first two lines are comments:

```
# Ponia metadata (Pegasus-compatible superset), one file per platform folder
# generator: PoniaMDM 2.1.0 pegasus-convert
```

- Line 1 is the same for every writer, so the files stay interchangeable.
- Line 2, `# generator: <app> <version> [<mode>]`, names the program that wrote the file. `<app>` is one
  word (`PoniaMDM`, `PoniaEmu`); `<mode>` is free text (`pegasus-convert`, `emuelec-import`). Only the
  comment lines at the very top count.

## 2. Who may change a file

| The file was written by | You may |
|---|---|
| your program (its `generator` names you) | rewrite it entirely |
| another program | add or change `x-core-tested` lines, and set `x-core` when a person confirms a core; nothing else. Keep its `generator` line |
| nobody named (no `generator` line: an older file, or one made by hand) | the same as for another program |

A program that converts a collection into a folder that already holds someone else's
`metadata.ponia.txt` does not replace it. It writes nothing, or writes its result elsewhere and says so.

## 3. The core fields

| Field | Where | Value | Meaning | Written by |
|---|---|---|---|---|
| `x-core` | game block | `<core>` | a core **chosen for this game**: a game-level `launch` in the source collection, a gamelist `<core>`, or a person's confirmation | converters, from the source; a tool, when a person confirms |
| `x-core-default` | collection block (a game block may override it) | `<core> [<source>]` | the **default** of the collection or system: a collection-level `launch`, an EmuELEC system default. `<source>` says where it comes from: `pegasus-collection`, `emuelec@<tag>` (the release the folder set matched), `emuelec-folder` | converters |
| `x-core-tested` | game block | one run per line: `<core> <target> ok\|fails [<date>]` | **real runs of this game**: the core started it and ran it (`ok`) or not (`fails`), on a build (`target`, `-` when not known), on a date (`YYYY-MM-DD`) | any program that ran the game |

Values:

- `<core>`: the engine's core names (`mamearcade`, `fbneo`, `mame2003_plus`, `mame2010`, the console
  cores of the front end). Lower case letters, digits and `_`.
- `<target>`: `windows-x64`, `linux-x86_64`, `linux-arm64`, `linux-armhf`, `android-v8a`,
  `android-v7a`, as `poniaident --target` spells them.
- `x-core-tested` keeps failures as well as successes: a core that does not start a game is what moves
  it back. A reader adds up several lines for the same core and build. A writer keeps one line per
  core and build, the latest run, and leaves every other line as it is (`merge_tested` does this).
  What counts as `ok` or `fails` is section 5.

```
collection: Arcade
x-core-default: mamearcade pegasus-collection

game: Batman Forever
file: batmanfr.zip
x-core-tested:
  mamearcade windows-x64 fails 2026-12-26
  mame2003_plus windows-x64 ok 2026-12-26
```

**A file without a `generator` line.** Its `x-core` may be a declaration or a run: older writers used
the one name for both. It is read as `x-core-default`, the weakest of the three, never as a choice for
the game and never as a run.

## 4. How the layers read them

`metadata_cores(collection, game, has_generator)` turns the fields of one game into the input of
`resolve_core`:

| Field | `ResolveInput` | Weight in `resolve_core` |
|---|---|---|
| `x-core` (file with a generator line) | `declaration`, source `metadata-game` | pinned: only a failure of this game on this core moves it (+900) |
| `x-core-default`, or `x-core` of a file without a generator line | `declaration`, source `metadata-default` | a default: any layer with evidence replaces it (+5) |
| `x-core-tested` | `tested` | L3 for this game: for the build asked for, every run ok `high` (+1000), mixed `medium`, none `fails` (-1500). Runs on other builds only are a hint (`l3_other_target`, never above `medium`, -500 for a failure), and `l3_targets` names the builds. For a core it covers, the results file `dat/l3/l3_results.tsv` is not read |

`x-core-tested` is L3: a front end that wants it calls `resolve_core` with `max_layer = L3`, whether or
not it loads the results file. A front end shows a run measured elsewhere with its build ("ran on
windows-x64").

The command line tool reads the `metadata.ponia.txt` in the folder of every archive it resolves
(`resolve`, and the `resolution` of `scan` / `identify`); `--no-metadata` turns that off. A choice for
the game (`x-core` of a file with a generator line) wins over a `--pegasus-root` declaration; a default
only fills in when there is none.

## 5. What counts as a run

The same rule for every program that writes `x-core-tested`, and for the runs in
`dat/l3/l3_results.tsv`. A run starts one game with one named core, with no fallback to another core,
and lets it run for a fixed number of frames (30 or more).

| Result | When | Written as |
|---|---|---|
| ok | the core accepted the content (its load call succeeded, the core reports the game started) **and** the requested number of frames ran to the end | `ok` |
| fails | the core refused the content: the load call failed, the core reported missing or wrong files, or it stopped (crashed, exited) before the frames were done | `fails` |
| no run | the core is not installed or could not be loaded itself; video or audio could not be opened; the person stopped it; the program timed out waiting; the test harness lost track | nothing |

- A run that only reached some frames without the core saying it started is not `ok`: a leftover log
  line from an earlier run looks the same.
- Picture and sound are not judged: a black screen with the frames done is still `ok`. Whether a game
  is good to play is a person's call, written as `x-core` with their confirmation, not as a run.
- Dependencies a run was given (a bios or parent zip next to the game) are part of the setup, not of
  the result; a run that fails only because the program did not pass them is not written.
- A program that tried several cores in a chain writes each core it actually started: the ones that
  refused as `fails`, the one that ran as `ok`, nothing for the cores after it.

## 6. Functions in `poniaident/metadata.h`

| Function | Use |
|---|---|
| `read_metadata(text, file)` | parse a whole file: generator line, collection blocks, games with their fields and files |
| `metadata_cores(file)` / `metadata_cores(collection, game, has_generator)` | the `ResolveInput` evidence of every game, or of one |
| `may_rewrite(file, app)` | section 2: whether `app` may rewrite the file entirely |
| `merge_tested(current, runs, date)` | the new value of `x-core-tested` with this program's runs written in |
| `find_generator`, `generator_line`, `tested_line` | the single lines, for a writer that builds the file itself |

`build_target()` (`core_choice.h`) gives the `<target>` of the program being compiled.
