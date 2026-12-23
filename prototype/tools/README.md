# Corpus tools

The engine is only worth what the numbers from a real collection say, so these scripts are
kept with it. They run on the machine that holds the collection, not on the build machine,
and need the `poniaident` binary (`$PONIAIDENT`, default `build/poniaident`) and Python 3.
Paths in the sampling scripts come from a constant at the top of each file; adjust them for
another machine.

## Building and classifying a sample

1. `build_sample.py` - walks the arcade folders, samples proportionally per folder with a
   fixed stride (the sample is deterministic, so numbers can be compared across builds),
   keeps unique set names, and adds every zip the dat marks `isbios`. Writes a CSV manifest
   and a tar to upload.
2. `add_parents.py` - reads the dat, walks `cloneof`/`romof` from every sampled set, and
   collects the ancestor zips that exist in the collection. Used to measure the same games
   with and without their parents next to them.
3. `classify.py` - runs the engine with several dats over a folder and reports how many
   archives are recognised, complete, missing another zip, or unknown. Point it at a second
   CSV name list to compare two folders on the same game list.

## Measuring against an answer key

4. `pegasus_truth.py <pegasus roms root> <sample folder> <dat> [<dat> ...]` - uses the
   `metadata.pegasus.txt` files of a collection as the answer: which title each file is, and
   whether it sits in a "hack" collection. Reports certain / probable / weak / unknown, the
   share the engine asserts (certain + probable), original versus hack, and lists the files
   worth a manual look. This is the fixed entry point for "measure again after a change".
5. `support_table.py <out.csv> <dat> [<dat> ...]` - flattens MAME / FBNeo xml dats into one
   core x set table (set, parent, the dat's own rating, flagged dumps). Short facts only,
   never the rom lists.
6. `core_check.py <sample folder> <dat> [<dat> ...]` - checks the engine's core answers
   against that table: is the first choice a core whose dat accepts the set, and does a core
   that rates the set "preliminary" lose to one that does not. It compares against the dats
   alone, so it says nothing about whether a core really plays the game.

"Asserted" in these reports means certain + probable; the engine itself only knows the four
confidence levels.
