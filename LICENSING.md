# Licensing

PoniaIdent is dual-licensed. Both options cover the same code; you pick one.

| | AGPL-3.0-or-later | Commercial |
|---|---|---|
| Cost | Free | Paid, per signed agreement |
| Your source code | Must be offered to your users | Stays closed |
| Derivative works | Must also be AGPL-3.0-or-later | No copyleft obligation |
| Network use | Users of a network service get the source too (AGPL section 13) | None |
| Typical user | Hobbyists, open-source projects, personal use | Integrators, vendors, paid distributions |

- Free option, full text: `LICENSE` (GNU AGPL v3, "or any later version")
- Commercial option: `LICENSE-COMMERCIAL.md`

SPDX-License-Identifier for the project as a whole:

    AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial

`LicenseRef-Ponia-Commercial` is a local identifier: it is not an OSI license and has no public text other than
`LICENSE-COMMERCIAL.md` and the signed agreement.

## What this covers, and what it does not

This license covers the identification engine, the command line tool and the free application - everything in this
repository.

It does **not** cover the planned Pro edition. Pro is a separate program distributed under the commercial license only:
its source is never published, and it is not part of this repository. This is deliberate - if Pro functionality lived in
the AGPL tree, any buyer could redistribute or rebuild it, and the paid edition would be worth nothing.

The boundary that keeps this legal: **Pro must not link against the AGPL engine.** It runs the free command line tool as
a separate process and exchanges files or JSON with it. No shared memory, no shared objects, no headers that expose the
engine's internals. Anything tighter makes Pro a derivative work of AGPL code, and then it can no longer be sold closed.

## Source file header

Every source file in this repository carries:

    // SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
    // Copyright (c) 2026 Ponia

Third-party files keep their own header and are listed in `NOTICE.md`.

## Contributions

Dual licensing only works while a single party owns the right to relicense. So:

- External contributions are accepted only under a contributor agreement that lets the maintainer distribute the
  contribution under both options. Do not merge a pull request that has not accepted it.
- **Do not copy code from PoniaEmu, Pegasus Frontend or any other GPL project into this repository.** Such code can
  never be sold under the commercial option, because relicensing needs the permission of every copyright holder. One
  copied function turns that file - and everything linked into it - into GPL-only (and GPL-only code cannot be
  relicensed to AGPL either unless its license allows it).
- Keep the identification core free of Qt and of any UI framework, so the same sources build into the free application
  and into a commercial integration without touching either license.

## Data files

No dat or xml file is bundled in this repository. The user imports a dat/xml file, or a front end ships a prebuilt
answer pack. The repository does carry tables of its own (`dat/README.md`): the L1 index sources (set names, drivers
and dependencies read from MAME's machine list), the EmuELEC system table and the L3 results of this project's own
runs; `Migration.md` gives the license and credit of each. The pack is built only from sources whose terms allow it (no non-commercial lists, see `NOTICE.md`); a
commercial product keeps the pack's own license notices.

## What is never licensed

No emulator cores, no ROMs, no ROM download sources are distributed with this software, under either option.
