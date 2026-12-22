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

## Source file header

Every source file that belongs to the dual-licensed core carries:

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
- Keep the identification core free of Qt and of any UI framework, so the same sources can be built into the free
  application and into a commercial integration without touching either license.

## What is never licensed

No emulator cores, no ROMs, no ROM download sources are distributed with this software, under either option. See
`NOTICE.md`.
