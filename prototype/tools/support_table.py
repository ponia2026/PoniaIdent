#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Flattens MAME / FBNeo style xml dats into one "core x set" support table.

Every dat describes the sets one core accepts, so the table answers "which cores take this
set, and how does that core's own dat rate it". Only short facts are kept (set name, parent,
rating, flagged dumps), never the rom lists themselves.

Usage:
    support_table.py <out.csv> <dat> [<dat> ...]

The core name comes from the dat file name, the same way the engine derives it.
"""

import csv
import os
import sys
import xml.etree.ElementTree as ET


def core_from_path(path):
    name = os.path.basename(path).lower()
    if "fbneo" in name or "finalburn" in name:
        return "fbneo"
    if "2003" in name:
        return "mame2003_plus"
    if "2010" in name:
        return "mame2010"
    if "mame" in name:
        return "mamearcade"
    return os.path.splitext(name)[0]


def load_dat(path):
    """Yields one dict per game / machine in an xml dat."""
    try:
        for _, element in ET.iterparse(path, events=("end",)):
            if element.tag not in ("game", "machine"):
                continue
            driver = element.find("driver")
            roms = element.findall("rom")
            yield {
                "set": element.get("name", ""),
                "parent": element.get("cloneof", ""),
                "romof": element.get("romof", ""),
                "bios": element.get("isbios") == "yes",
                "status": driver.get("status", "") if driver is not None else "",
                "baddump": sum(1 for rom in roms if rom.get("status") == "baddump"),
                "nodump": sum(1 for rom in roms if rom.get("status") == "nodump"),
                "roms": len(roms),
            }
            element.clear()
    except ET.ParseError as error:
        # The engine's own reader tolerates a dat that stops early; every complete entry read
        # so far is still a true statement, so keep them and say so.
        sys.stderr.write("warning: %s is not well formed (%s); kept the entries before it\n"
                         % (os.path.basename(path), error))


def build(paths):
    """core -> set name -> row"""
    table = {}
    for path in paths:
        core = core_from_path(path)
        rows = table.setdefault(core, {})
        for row in load_dat(path):
            if row["set"]:
                rows.setdefault(row["set"], row)
    return table


FIELDS = ["core", "set", "parent", "romof", "bios", "status", "baddump", "nodump", "roms"]


def write_csv(table, out_path):
    with open(out_path, "w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=FIELDS)
        writer.writeheader()
        for core in sorted(table):
            for name in sorted(table[core]):
                row = dict(table[core][name])
                row["core"] = core
                writer.writerow(row)


def main():
    if len(sys.argv) < 3:
        sys.stderr.write(__doc__)
        return 2
    table = build(sys.argv[2:])
    write_csv(table, sys.argv[1])
    for core in sorted(table):
        rows = table[core].values()
        by_status = {}
        for row in rows:
            by_status[row["status"] or "-"] = by_status.get(row["status"] or "-", 0) + 1
        print("%-14s %6d sets  %s" % (core, len(table[core]), by_status))
    return 0


if __name__ == "__main__":
    sys.exit(main())
