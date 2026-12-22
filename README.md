# PoniaIdent

ROM library identification and romset audit tool for arcade and console collections.

Point it at a ROM folder and it tells you what each set actually is, which emulator core it needs, and which ROMs are
missing or come from a different romset version. Identification is content-based (SHA1 or CRC32 + size over every file
inside the archive), so renamed folders and localized file names do not break it.

Independent commercial product. It ships no emulator cores and no ROMs, and it is not part of the PoniaEmu project.

## Status

Pre-alpha, design phase. Design and handoff notes live in `docs/` on the author's machine and are deliberately not
tracked in this repository.

## Licensing

Copyright (c) 2026 Ponia. All rights reserved.

Distribution and source terms will be published before the first public build. Nothing in this repository is licensed
for reuse yet.
