#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Checks the engine's core answers against the cores' own support table.

For every archive whose name is a set in at least one dat, the table says which cores accept
it. The engine's first choice should be one of them, and a core that rates the set
"preliminary" should not beat one that does not. This measures the answer against the dats
alone; it says nothing about whether the core really plays the game (that needs a run).

Usage:
    core_check.py <sample folder> <dat> [<dat> ...]

The poniaident binary comes from $PONIAIDENT (default build/poniaident).
"""

import json
import os
import subprocess
import sys
import tempfile
from collections import Counter

import support_table


def scan(binary, folder, dats):
    with tempfile.NamedTemporaryFile(delete=False, suffix=".json") as dump:
        path = dump.name
    # Sources keep the order they were given: the first one wins a tie.
    command = [binary, "scan", folder]
    for dat in dats:
        command += ["--dat", dat]
    command += ["--all", "--json"]
    with open(path, "w", encoding="utf-8") as out:
        subprocess.run(command, stdout=out, check=True)
    with open(path, encoding="utf-8") as handle:
        report = json.load(handle)
    os.unlink(path)
    return report


def main():
    if len(sys.argv) < 3:
        sys.stderr.write(__doc__)
        return 2
    folder, dats = sys.argv[1], sys.argv[2:]
    binary = os.environ.get("PONIAIDENT", "build/poniaident")
    table = support_table.build(dats)

    tally = Counter()
    problems = []
    for archive in scan(binary, folder, dats)["archives"]:
        name = os.path.basename(archive["path"])
        stem = name.rsplit(".", 1)[0]
        rows = {core: sets[stem] for core, sets in table.items()
                if stem in sets and not sets[stem]["bios"]}
        if not rows:
            tally["name not a game set in any dat"] += 1
            continue
        tally["archives named after a set"] += 1

        choice = archive["core_choice"]
        primary = choice["core"]
        options = [o["core"] for o in choice["options"]]

        if not primary:
            tally["no core given"] += 1
            problems.append((name, "no core", sorted(rows), ""))
            continue
        if primary in rows:
            tally["first choice accepted by its dat"] += 1
        else:
            tally["first choice NOT in any dat for this set"] += 1
            problems.append((name, "unsupported first choice", sorted(rows), primary))

        if any(core in rows for core in options):
            tally["some listed core accepts it"] += 1
        else:
            tally["no listed core accepts it"] += 1

        rating = rows.get(primary, {}).get("status", "")
        if rating in ("preliminary", "imperfect"):
            better = [core for core, row in rows.items()
                      if row["status"] == "good" and core != primary]
            tally["first choice rated " + rating] += 1
            if rating == "preliminary" and better:
                tally["preliminary first choice although another core says good"] += 1
                problems.append((name, "preliminary while %s says good" % better, sorted(rows), primary))

    total = tally["archives named after a set"]
    print("archives named after a set: %d" % total)
    for key, count in sorted(tally.items()):
        if key == "archives named after a set":
            continue
        share = "" if "named" in key else "  %5.1f%%" % (100.0 * count / max(1, total))
        print("  %-62s %4d%s" % (key, count, share))

    if problems:
        print("\nlook at these by hand:")
        for name, kind, supporters, primary in problems[:40]:
            print("  %-18s %-44s dats=%s first=%s" % (name, kind, ",".join(supporters), primary or "-"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
