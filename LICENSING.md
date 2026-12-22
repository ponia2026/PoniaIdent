# Licensing

PoniaIdent is dual-licensed. Both options cover the same code; you pick one.

| | GPL-3.0-or-later | Commercial |
|---|---|---|
| Cost | Free | Paid, per signed agreement |
| Your source code | Must be offered to your users | Stays closed |
| Derivative works | Must also be GPL-3.0-or-later | No copyleft obligation |
| Typical user | Hobbyists, open-source projects, personal use | Integrators, vendors, paid distributions |

- Free option, full text: `LICENSE` (GNU GPL v3, "or any later version")
- Commercial option: `LICENSE-COMMERCIAL.md`

SPDX-License-Identifier for the project as a whole:

    GPL-3.0-or-later OR LicenseRef-Ponia-Commercial

`LicenseRef-Ponia-Commercial` is a local identifier: it is not an OSI license and has no public text other than
`LICENSE-COMMERCIAL.md` and the signed agreement.

## What this covers, and what it does not

This license covers the identification engine, the command line tool and the free application - everything in this
repository.

It does **not** cover the planned Pro edition. Pro is a separate program distributed under the commercial license only:
its source is never published, and it is not part of this repository. This is deliberate - if Pro functionality lived in
the GPL tree, any buyer could redistribute or rebuild it, and the paid edition would be worth nothing.

The boundary that keeps this legal: **Pro must not link against the GPL engine.** It runs the free command line tool as
a separate process and exchanges files or JSON with it. No shared memory, no shared objects, no headers that expose the
engine's internals. Anything tighter makes Pro a derivative work of GPL code, and then it can no longer be sold closed.

## Source file header

Every source file in this repository carries:

    // SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
    // Copyright (c) 2026 Ponia

Third-party files keep their own header and are listed in `NOTICE.md`.

## Contributions

Dual licensing only works while a single party owns the right to relicense. So:

- External contributions are accepted only under a contributor agreement that lets the maintainer distribute the
  contribution under both options. Do not merge a pull request that has not accepted it.
- **Do not copy code from PoniaEmu, Pegasus Frontend or any other GPL project into this repository.** Such code can
  never be sold under the commercial option, because relicensing needs the permission of every copyright holder. One
  copied function turns that file - and everything linked into it - into GPL-only.
- Keep the identification core free of Qt and of any UI framework, so the same sources build into the free application
  and into a commercial integration without touching either license.

## Data files

No romset metadata is bundled. The user imports a dat/xml file, or the tool fetches it on the user's machine from the
project that publishes it. Bundling would drag the upstream project's license into a commercial product; see
`NOTICE.md`.

## What is never licensed

No emulator cores, no ROMs, no ROM download sources are distributed with this software, under either option.
