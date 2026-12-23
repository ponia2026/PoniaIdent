#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Builds the arcade answer pack and records exactly what went into it.

    build_arcade_pack.py --poniaident build/poniaident --out poniaident-arcade.pidb         --mame mame.xml         --mame2003plus "MAME 2003-Plus XML.xml"         [--mame2003plus-core mame2003-plus.xml]         [--manifest dat/MANIFEST.json]

The lists are given as local files (this tool never downloads); the usual sources are
  MAME         the output of `mame -listxml` of the MAME release the front end's core matches (GPL-2.0-or-later)
  MAME 2003+   https://github.com/libretro/libretro-database  metadat/mame/MAME 2003-Plus XML.xml
The MAME 2010 list (0.139 lineage, commercial use forbidden, no license file) is not part of the pack.
No list with a non-commercial license goes into this pack. A list of such a core can be loaded by the
user on their own machine with --dat; it is never part of the shipped pack.

--mame2003plus-core is the list published with the mame2003-plus core. Its newest releases are
cut off in the middle of the file, so only the complete sets of it are kept, and the sets that
only the libretro-database copy has are added behind them (same sets, never duplicated).

The pack order is the tie-break order of the engine: the light core first, the current MAME last.
With --manifest, a "packs" entry (inputs with hashes and set counts, the pack's own hash and
size, the engine version) is added to or replaced in that JSON file.
"""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def read_text(path):
    with open(path, encoding="utf-8", errors="replace") as handle:
        return handle.read()


def set_names(text):
    # The name attribute is not always the first one (isbios="yes" can come before it).
    return re.findall(r'<(?:game|machine)\b[^>]*?\bname="([^"]+)"', text)


def merge_2003plus(core_path, extra_path, out_path):
    """The complete part of the core's list, then what only the other copy has."""
    core = read_text(core_path)
    extra = read_text(extra_path)
    head = core[: core.rindex("</game>") + len("</game>")]
    have = set(set_names(head))
    added = []
    for m in re.finditer(r'\t<game name="([^"]+)".*?</game>', extra, re.S):
        if m.group(1) not in have:
            added.append(m.group(0))
    with open(out_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(head + "\n" + "\n".join(added) + "\n</mame>\n")
    return len(have), len(added)


# What each input is, by file name, recorded next to its hash so the license travels with the pack.
LICENSES = {
    "mame.xml": {"origin": "mame -listxml, MAME 0.289", "license": "GPL-2.0-or-later (program output; see PACK-LICENSE.md)"},
    "mame2003-plus.xml": {"origin": "libretro-database metadat/mame + mame2003-plus core list",
                          "license": "CC BY-SA 4.0 (file); MAME 0.78 information is free for any use"},
    "MAME 2003-Plus XML.xml": {"origin": "libretro-database metadat/mame + mame2003-plus core list",
                               "license": "CC BY-SA 4.0 (file); MAME 0.78 information is free for any use"},
}


def describe(path, sets=None):
    return {
        "file": os.path.basename(path),
        "bytes": os.path.getsize(path),
        "sha256": sha256(path),
        "sets": sets if sets is not None else len(set_names(read_text(path))),
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--poniaident", required=True, help="the poniaident command line tool")
    ap.add_argument("--out", required=True)
    ap.add_argument("--mame", required=True)
    ap.add_argument("--mame2010", help="not part of the shipped pack: its license forbids commercial use")
    ap.add_argument("--mame2003plus", required=True)
    ap.add_argument("--mame2003plus-core")
    ap.add_argument("--manifest")
    args = ap.parse_args()

    work = tempfile.mkdtemp(prefix="arcade_pack_")
    note = ""
    third = args.mame2003plus
    if args.mame2003plus_core:
        # The core is detected from the file name, so the merged copy keeps the usual name.
        third = os.path.join(work, "MAME 2003-Plus XML.xml")
        kept, added = merge_2003plus(args.mame2003plus_core, args.mame2003plus, third)
        note = "mame2003-plus: %d complete sets from the core's list + %d only in the other copy" % (kept, added)

    inputs = [third] + ([args.mame2010] if args.mame2010 else []) + [args.mame]
    cmd = [args.poniaident, "pack", args.out]
    for path in inputs:
        cmd += ["--dat", path]
    subprocess.run(cmd, check=True)
    version = subprocess.run([args.poniaident, "--version"], capture_output=True, text=True).stdout.strip()

    entry = {
        "id": "arcade",
        "file": os.path.basename(args.out),
        "bytes": os.path.getsize(args.out),
        "sha256": sha256(args.out),
        "built_with": version,
        "sources": [dict(describe(p), **LICENSES.get(os.path.basename(p), {})) for p in inputs],
    }
    entry["sets"] = sum(s["sets"] for s in entry["sources"])
    if note:
        entry["note"] = note
    print(json.dumps(entry, indent=2))

    if args.manifest:
        with open(args.manifest, encoding="utf-8") as handle:
            manifest = json.load(handle)
        packs = [p for p in manifest.get("packs", []) if p.get("id") != "arcade"]
        packs.append(entry)
        manifest["packs"] = packs
        with open(args.manifest, "w", encoding="utf-8", newline="\n") as handle:
            json.dump(manifest, handle, indent=2, ensure_ascii=False)
            handle.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
