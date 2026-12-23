# License of the answer pack

This applies to `poniaident-arcade.pidb` (the arcade answer pack), not to the PoniaIdent program. The program is
AGPL-3.0-or-later or commercial, see `LICENSING.md`.

## What the pack is

A compiled table of facts read from the lists named in `ATTRIBUTION.md`: set names, parents, titles, driver ratings,
ROM file names, sizes and CRC32 values. It holds no ROM data, no emulator and no dat file. Its inputs, sizes, hashes and
their licenses are recorded in `dat/MANIFEST.json` and printed in the release notes.

## Terms

1. The pack is offered under **[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)**: credit the sources in
   `ATTRIBUTION.md` (ship that file with the pack, or reproduce it in your credits), and share changed or derived
   versions of the pack under the same license.
2. The obligation sits on the **data**: copies of the pack, changes to it, and databases a program writes out that
   reproduce its content. It does not sit on a program that only reads the pack.
3. Do not add terms to the pack or lock it with technical measures (CC BY-SA 4.0 sections 2(a)(5)(c) and 3(b)(3)): no
   encrypting it or tying it to a license check so that only some users can read it.
4. The sources are MAME 0.289 and MAME 2003-Plus only. **There is no FBNeo data and no MAME 2010 data in the pack.**

## What is not settled

**Not legal advice, and not reviewed by a lawyer.** If you ship the pack in a paid product, have these checked first:

- `mame -listxml` output is the serialization of MAME's driver tables. The FSF's general view is that a program's output
  is not covered by the program's license, but the same FAQ leaves out output that copies substantial text from the
  program. Whether the list falls under that exception is open. The facts in it (names, years, CRC32) are facts, and the
  MAME 0.78 terms say the information in the source is free for any use, but that is an argument, not a confirmed answer.
- The 2003-Plus list is published by libretro-database under CC BY-SA 4.0; the program it describes is under MAME's
  older non-commercial license, which says the information in the source is free for any use.

A match against the pack says what a set is and which files it lists. It does not say that a core runs it.

## Building your own

`prototype/tools/build_arcade_pack.py` builds the pack from lists you obtain yourself. A pack you build from other
lists (for example a user-supplied FBNeo dat) is yours and falls under those lists' terms, not this file.
