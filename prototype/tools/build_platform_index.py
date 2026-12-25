#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Builds the L1 platform index: one line per romset, `<romset>\t<driver source file>`.

The index only records which driver file describes a romset (a fact), never the dat's rom lists,
so it can live in the repository while the dat itself stays out.

usage: build_platform_index.py <out.tsv> <dat.xml> [<dat.xml> ...]

Earlier dats win when two of them describe the same romset. Both `<machine>` (current MAME) and
`<game>` (older listxml) elements are read. The dat is streamed, so a 300 MB listxml is fine.
"""
import sys
import xml.etree.ElementTree as ET


def read_dat(path, index):
    added = 0
    for _event, element in ET.iterparse(path, events=("end",)):
        if element.tag not in ("machine", "game"):
            continue
        name = element.get("name")
        source = element.get("sourcefile")
        if name and source and name not in index:
            index[name] = source.replace("\\", "/")
            added += 1
        element.clear()
    return added


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    out_path, dats = argv[1], argv[2:]
    index = {}
    for dat in dats:
        added = read_dat(dat, index)
        print("%s: +%d" % (dat, added), file=sys.stderr)
    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        for name in sorted(index):
            out.write("%s\t%s\n" % (name, index[name]))
    print("wrote %s: %d romsets" % (out_path, len(index)), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
