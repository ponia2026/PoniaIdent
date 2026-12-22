# Corpus tools

The engine is only worth what the numbers from a real collection say, so these three scripts
are kept with it. They run on the machine that holds the collection (Windows in our case),
not on the build machine.

1. `build_sample.py` — walks the arcade folders, samples proportionally per folder with a
   fixed stride (the sample is deterministic, so numbers can be compared across builds),
   keeps unique set names, and adds every zip the dat marks `isbios`. Writes a CSV manifest
   and a tar to upload.
2. `add_parents.py` — reads the dat, walks `cloneof`/`romof` from every sampled set, and
   collects the ancestor zips that exist in the collection. Used to measure the same games
   with and without their parents next to them.
3. `classify.py` — runs the engine with several dats over a folder and reports how many
   archives are recognised, complete, missing another zip, or unknown. Point it at a second
   CSV name list to compare two folders on the same game list.

Paths come from a constant at the top of each script; adjust them for another machine.
