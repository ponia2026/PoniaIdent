#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Builds the EmuELEC system table used to guess which release a ROM drive was made for.

usage: build_emuelec_table.py <out.tsv> <tag>=<es_systems file> [<tag>=<file> ...]

Each file is the upstream es_systems definition of one release: XML (`es_systems.cfg`, up to
v4.7) or JSON (`es_systems.json`, v4.8 and later). Output columns, tab separated:

  tag  system  emulator_index  emulator  kind  core  default

`kind` is `libretro` for emulators that load a .so core and `standalone` for everything else.
`default` is 1 for the core the definition marks as the default.
"""
import json
import sys
import xml.etree.ElementTree as ET


def rows_from_xml(path):
    root = ET.parse(path).getroot()
    for system in root.iter("system"):
        name = (system.findtext("name") or "").strip()
        if not name:
            continue
        found = False
        for index, emulator in enumerate(system.iter("emulator")):
            for core in emulator.iter("core"):
                found = True
                yield name, index, emulator.get("name", ""), (core.text or "").strip(), core.get("default") == "true"
        if not found:
            # A system that runs scripts directly (ports) has no emulator list, but its folder
            # still belongs to the release and must count in the fingerprint.
            yield name, -1, "", "", False


def rows_from_json(path):
    with open(path, encoding="utf-8") as handle:
        data = json.load(handle)
    for system in data.get("systems", []):
        name = system.get("name", "").strip()
        if not name:
            continue
        found = False
        for index, emulator in enumerate(system.get("emulators", [])):
            for core in emulator.get("cores", []):
                found = True
                yield name, index, emulator.get("name", ""), core.get("name", ""), bool(core.get("default"))
        if not found:
            yield name, -1, "", "", False


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    out_path = argv[1]
    lines = []
    for spec in argv[2:]:
        tag, _, path = spec.partition("=")
        reader = rows_from_json if path.lower().endswith(".json") else rows_from_xml
        for name, index, emulator, core, default in reader(path):
            if not core:
                kind = "none"
            else:
                kind = "libretro" if emulator == "libretro" else "standalone"
            lines.append("\t".join([tag, name, str(index), emulator, kind, core, "1" if default else "0"]))
    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        out.write("\n".join(lines) + "\n")
    print("wrote %s: %d rows" % (out_path, len(lines)), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
