# Third party license texts

Verbatim copies, so that anything shipping data derived from these projects can ship the license
text next to it instead of only a link. None of these files changes the license of PoniaIdent
itself (see `LICENSE` and `LICENSING.md` in the repository root).

| File | What it is | Taken from | Needed when you ship |
|---|---|---|---|
| `MAME-COPYING.txt` | MAME's own license statement (GPL-2.0, with a note that "MAME" is a registered trademark of Gregory Ember) | `COPYING` at tag `mame0289` of https://github.com/mamedev/mame | `dat/index/romset_to_sourcefile.tsv` / `.pidx`, or an answer pack built from MAME's list |
| `GPL-2.0.txt` | The GNU General Public License, version 2 | `docs/legal/GPL-2.0` at tag `mame0289` of https://github.com/mamedev/mame | the files above, and `emuelec_systems.tsv` (EmuELEC's original files are GPL-2.0-or-later) |
| `FBNeo-license.txt` | FinalBurn Neo's license | `src/license.txt` on the master branch of https://github.com/finalburnneo/FBNeo | only a **free, non-commercial** tool that bundles an FBNeo dat. FBNeo's terms require this text verbatim. |

This repository ships **no FBNeo data**. `FBNeo-license.txt` is here for downstream free tools
(PoniaMDM) that bundle an FBNeo dat; a commercial product must not bundle FBNeo data at all.

How each file may be shipped and credited: `Migration.md` in the repository root.
