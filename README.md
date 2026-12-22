# PoniaIdent

ROM library identification and romset audit tool for arcade and console collections.

Point it at a ROM folder and it tells you what each set actually is, which emulator core it needs, and which ROMs are
missing or come from a different romset version. Identification is content-based (SHA1 or CRC32 + size over every file
inside the archive), so renamed folders and localized file names do not break it.

Ships no emulator cores and no ROMs, and it is not part of the PoniaEmu project.

## Status

Pre-alpha, design phase. Design and handoff notes live in `docs/` on the author's machine and are deliberately not
tracked in this repository.

## Licensing

Dual-licensed: **GPL-3.0-or-later** for open-source use, or a **commercial license** for closed products and paid
distributions.

- `LICENSING.md` - which option applies, the header every source file must carry, contribution policy
- `LICENSE` - full text of GPL-3.0-or-later
- `LICENSE-COMMERCIAL.md` - commercial terms and how to obtain one
- `NOTICE.md` - third-party components, and what is never included

SPDX-License-Identifier: `GPL-3.0-or-later OR LicenseRef-Ponia-Commercial`

Copyright (c) 2026 Ponia.
