#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Measures the engine against a Pegasus collection instead of against its own dat.

A dat says what a set *should* contain; it cannot say whether the engine named the right
game. The Pegasus front end metadata in a collection does: it maps every file to a title a
human wrote, and it keeps the bootlegs ("... hack" collections) apart from the originals.
That is the only way to see a wrong answer (the archive identified as a different game) as
opposed to a missing one.

Usage:
    pegasus_truth.py <pegasus roms root> <sample folder> <dat> [<dat> ...]

The roms root is the folder that holds the collection folders, each with a
metadata.pegasus.txt. Archives in the sample folder are matched by file name.
"""

import json
import os
import re
import subprocess
import sys
import tempfile
from collections import Counter


def read_metadata(root):
    """file name (lower case) -> (title, collection folder)"""
    truth = {}
    for directory, _, files in os.walk(root):
        if "metadata.pegasus.txt" not in files:
            continue
        folder = os.path.basename(directory)
        title = ""
        with open(os.path.join(directory, "metadata.pegasus.txt"), encoding="utf-8-sig",
                  errors="replace") as handle:
            for line in handle:
                game = re.match(r"^game:\s*(.+)$", line)
                if game:
                    title = game.group(1).strip()
                    continue
                entry = re.match(r"^file:\s*(.+)$", line)
                if entry and title:
                    truth.setdefault(entry.group(1).strip().lower(), (title, folder))
    return truth


def scan(binary, folder, dats):
    with tempfile.NamedTemporaryFile(delete=False, suffix=".json") as dump:
        path = dump.name
    # Sources keep the order they were given: the first one wins a tie.
    command = [binary, "scan", folder]
    for dat in dats:
        command += ["--pack" if dat.endswith(".pidb") else "--dat", dat]
    command += ["--all", "--json"]
    with open(path, "w", encoding="utf-8") as out:
        subprocess.run(command, stdout=out, check=True)
    with open(path, encoding="utf-8") as handle:
        report = json.load(handle)
    os.unlink(path)
    return report


def main():
    if len(sys.argv) < 4:
        sys.stderr.write(__doc__)
        return 2
    root, sample, dats = sys.argv[1], sys.argv[2], sys.argv[3:]
    binary = os.environ.get("PONIAIDENT", "build/poniaident")

    truth = read_metadata(root)
    if not truth:
        sys.stderr.write("no metadata.pegasus.txt under %s\n" % root)
        return 2

    rows = []
    for archive in scan(binary, sample, dats)["archives"]:
        name = archive["path"].rsplit("/", 1)[-1]
        known = truth.get(name.lower())
        if not known:
            continue   # bios and device zips are not games in the collection
        title, folder = known
        rows.append((name, title, "hack" in folder.lower(),
                     archive["candidates"][0] if archive["candidates"] else None))

    tally = Counter()
    for _, _, _, best in rows:
        tally[best["confidence"] if best else "none"] += 1
    total = len(rows)
    asserted = tally["certain"] + tally["probable"]
    runnable = sum(1 for _, _, _, best in rows
                   if best and best["completeness"] >= 0.999 and not best.get("needs_parent"))

    print("games with metadata: %d" % total)
    for key in ("certain", "probable", "weak", "unknown", "none"):
        print("  %-9s %3d  %5.1f%%" % (key, tally[key], 100.0 * tally[key] / total))
    print("  asserted  %3d  %5.1f%%" % (asserted, 100.0 * asserted / total))
    print("  runnable  %3d  %5.1f%%   (complete and no parent zip missing)"
          % (runnable, 100.0 * runnable / total))

    print("\nby collection kind:")
    for kind in (False, True):
        subset = [row for row in rows if row[2] == kind]
        ok = sum(1 for row in subset
                 if row[3] and row[3]["confidence"] in ("certain", "probable"))
        print("  %-6s %3d games, asserted %3d (%5.1f%%)"
              % ("hack" if kind else "normal", len(subset), ok, 100.0 * ok / max(1, len(subset))))

    split = sum(1 for _, _, _, best in rows if best and best.get("split_package"))
    relation = sum(1 for _, _, _, best in rows if best and best.get("relation_only"))
    print("\n  asserted split packages: %d, name relations: %d" % (split, relation))

    print("\nlook at these by hand (different set name, or nothing confident):")
    for name, title, _, best in rows:
        if best and best["confidence"] in ("certain", "probable") and best["set"] == name[:-4]:
            continue
        print("  %-18s %-24s %-9s %s"
              % (name, title[:22], best["confidence"] if best else "none",
                 best["set"] if best else "-"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
