# PoniaIdent

ROM library identification and romset audit tool for arcade and console collections.

Point it at a ROM folder and it tells you what each set actually is, which emulator core it needs, and which ROMs are
missing or come from a different romset version. Identification is content-based (SHA1 or CRC32 + size over every file
inside the archive), so renamed folders and localized file names do not break it.

It is upstream of the dat-driven repair tools, not a replacement for them: clrmamepro and RomVault start from "you
already know which dat you want", PoniaIdent starts from "a pile of archives nobody can name".

Ships no emulator cores, no ROMs and no romset metadata. It is not part of the PoniaEmu project.

## Status

Pre-alpha, design phase. Design and handoff notes live in `docs/` on the author's machine and are deliberately not
tracked in this repository.

## Licensing

Dual-licensed: **GPL-3.0-or-later** for open-source use, or a **commercial license** for closed products and paid
distributions.

- `LICENSING.md` - which option applies, what is out of scope, the header every source file must carry, contribution policy
- `LICENSE` - full text of GPL-3.0-or-later
- `LICENSE-COMMERCIAL.md` - commercial terms and how to obtain one
- `NOTICE.md` - third-party components, and what is never included

A paid edition, if released, is a separate proprietary program: it is not in this repository, it runs the free command
line tool as a separate process, and it does not link against this code.

SPDX-License-Identifier: `GPL-3.0-or-later OR LicenseRef-Ponia-Commercial`

Copyright (c) 2026 Ponia.
