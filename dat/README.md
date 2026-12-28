# dat/

Data the engine reads, kept apart from the code. Only facts that can be republished are tracked in
git (the L1 index and the results of real runs this project made); dats and packs stay out (see
`.gitignore`).

| Path | In git | What it is | How to get it |
|---|---|---|---|
| `MANIFEST.json` | yes | inputs, sizes and hashes of the answer pack build | written by `prototype/tools/build_arcade_pack.py` |
| `index/romset_to_sourcefile.tsv` | yes | L1 index: romset -> MAME driver file, 50,368 lines (MAME 0.289) | `prototype/tools/build_platform_index.py out.tsv mame.xml` |
| `index/romset_dependencies.tsv` | yes | L1 dependency table: romset -> romsets it needs (parent, bios, device), 31,944 lines (MAME 0.289) | `prototype/tools/build_dependency_index.py out.tsv mame.xml` (devices from `prototype/tools/dependency_devices.txt`) |
| `index/romset_to_sourcefile.pidx` | no | the same index in binary form, what front ends ship | `poniaident platform <any folder> --index index/romset_to_sourcefile.tsv --write-index index/romset_to_sourcefile.pidx` |
| `mame.xml` | no | MAME 0.289 `-listxml` output (GPL-2.0-or-later) | run `mame -listxml > mame.xml` with MAME 0.289 |
| `versions/mame2003-plus.xml` | no | MAME 2003-Plus list (CC BY-SA 4.0) | `metadat/mame/MAME 2003-Plus XML.xml` in https://github.com/libretro/libretro-database |
| `versions/mame2010.xml` | no | MAME 2010 list (CC BY-SA 4.0) | `metadat/mame/MAME 2010 XML.xml` in the same repository |
| `fbneo_arcade.dat` | no | FBNeo 1.0.0.03 list (9,269 sets, 6,323 clones, 179,026 roms); **non-commercial**, local development only | `fbneo -listinfo` on your own FBNeo install. **Never shipped**: the repository and every release carry no FBNeo data, and a paid product may not bundle it (see `../licenses/FBNeo-license.txt`) |
| `poniaident-arcade.pidb` | no | L2 answer pack (released as an attachment) | `prototype/tools/build_arcade_pack.py` |
| `l3/l3_results.tsv` | yes | L3: real runs this project made, romset + content hash + core -> runs that started / did not, per batch (`arcade-pegasus-mame`: 331 runs of 230 MAME family romsets, Android 64-bit; `mdm-20261228`: 1,468 runs that started, PoniaMDM on Windows x64, FBNeo bios set; `mdm-20261228-emuelec`: 104 runs that started, an EmuELEC arcade folder, same setup; `mdm-20261228-more`: 4 more runs that started, same setup). A content key must not come from FBNeo data: a set FBNeo's dat identified is keyed by the archive's own content (`crc32-archive-…`) | `prototype/tools/l3_add_runs.py l3/l3_results.tsv scan.json runs.csv --source <batch> --target <build>` |

The EmuELEC system table used by L0 is `prototype/data/emuelec_systems.tsv` (tracked; built by
`prototype/tools/build_emuelec_table.py` from the upstream `es_systems` definitions, v3.9 to v4.8).

Programs find these files through the `PONIA_DAT_DIR` environment variable, then next to the
program; nothing is read from a path compiled into the engine. Licensing and credits for each
file: `../Migration.md` and `../licenses/`.
