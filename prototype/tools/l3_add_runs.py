#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Adds a batch of real runs to the L3 results file (dat/l3/l3_results.tsv).

usage: l3_add_runs.py <results.tsv> <scan.json> <runs.csv> --source NAME --target TARGET [--date YYYY-MM-DD]

  scan.json  `poniaident scan <folder> -r --json` (or `identify --json`) of the archives that were
             run. It gives each archive its content key (l3_key), which names the set the archive
             was identified as and what it holds, never the file name.
  runs.csv   one line per run, UTF-8 with a header: file, core, result (ok | fails), and optionally
             core_build, frames (how many frames the run lasted) and reason (free text, kept for
             tracing only). `file` is the archive's path or file name as the scan saw it.
  --source   a name for the batch. Adding a batch again under the same name replaces it, so a
             corrected batch is simply added again.
  --target   the build the runs were made on (android-v8a, linux-arm64, ...).

What counts as "ok" or "fails", and what is not written at all, is METADATA.md section 5; an "ok"
run that names fewer than 30 frames is refused. Runs of an
archive the scan gives no content key (nothing identified, a bios) are left out and listed. The
results file holds romset names, content hashes, core names and counts only.
"""
import csv
import json
import os
import re
import sys
from datetime import date

COLUMNS = ["romset", "hash_algo", "hash", "core", "ok", "fails", "target", "core_build", "last_run", "source"]
NAME = re.compile(r"^[a-z0-9_]{1,64}$")
MIN_FRAMES = 30  # METADATA.md section 5: the shortest run that counts
HEADER_NOTE = (
    "# Real runs of romsets on cores, made by this project. One line per batch, content and core; the\n"
    "# engine adds the lines up (see prototype/src/engine/include/poniaident/l3.h). Built by\n"
    "# prototype/tools/l3_add_runs.py.\n"
)


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(2)


def read_keys(scan_path):
    """file path and lowercase file name -> l3_key, from a poniaident scan or identify document."""
    with open(scan_path, encoding="utf-8") as handle:
        document = json.load(handle)
    keys = {}
    for archive in document.get("archives", []):
        key = archive.get("l3_key") or {}
        path = archive.get("path", "")
        keys[path] = key
        keys.setdefault(os.path.basename(path).lower(), key)
    return keys


def read_runs(runs_path):
    with open(runs_path, encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        missing = {"file", "core", "result"} - set(reader.fieldnames or [])
        if missing:
            fail("%s: missing column(s) %s" % (runs_path, ", ".join(sorted(missing))))
        return list(reader)


def read_results(path):
    if not os.path.exists(path):
        return []
    rows = []
    header = None
    with open(path, encoding="utf-8", newline="") as handle:
        for line in handle:
            line = line.rstrip("\r\n")
            if not line or line.startswith("#"):
                continue
            fields = line.split("\t")
            if header is None:
                header = fields
                continue
            rows.append({name: fields[i] if i < len(fields) else "" for i, name in enumerate(header)})
    return rows


def write_results(path, rows):
    rows.sort(key=lambda r: (r["romset"], r["hash_algo"], r["hash"], r["core"], r["target"], r["source"]))
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    temporary = path + ".tmp"
    with open(temporary, "w", encoding="utf-8", newline="\n") as out:
        out.write(HEADER_NOTE)
        out.write("\t".join(COLUMNS) + "\n")
        for row in rows:
            out.write("\t".join(str(row.get(name, "")) for name in COLUMNS) + "\n")
    os.replace(temporary, path)


def add_batch(results_path, scan_path, runs_path, source, target, run_date):
    if not NAME.match(source.replace("-", "_")):
        fail("--source: letters, digits, '-' and '_' only")
    keys = read_keys(scan_path)
    counts = {}
    skipped = []
    for run in read_runs(runs_path):
        name = run["file"].strip()
        core = run["core"].strip()
        result = run["result"].strip().lower()
        if result not in ("ok", "fails"):
            fail("%s: result is ok or fails, not %r" % (name, run["result"]))
        if not NAME.match(core):
            fail("%s: core %r is not a core name" % (name, core))
        frames = (run.get("frames") or "").strip()
        if frames:
            if not frames.isdigit():
                fail("%s: frames is a whole number, not %r" % (name, frames))
            if result == "ok" and int(frames) < MIN_FRAMES:
                fail("%s: an ok run lasts at least %d frames, this one %s" % (name, MIN_FRAMES, frames))
        key = keys.get(name) or keys.get(os.path.basename(name).lower())
        if not key or not key.get("hash"):
            skipped.append(name)
            continue
        build = (run.get("core_build") or "").strip()
        group = (key["romset"], key["hash_algo"], key["hash"], core, build)
        ok, fails = counts.get(group, (0, 0))
        counts[group] = (ok + (result == "ok"), fails + (result == "fails"))

    rows = [row for row in read_results(results_path) if row.get("source") != source]
    for (romset, algo, hash_, core, build), (ok, fails) in counts.items():
        rows.append({"romset": romset, "hash_algo": algo, "hash": hash_, "core": core, "ok": ok, "fails": fails,
                     "target": target, "core_build": build, "last_run": run_date, "source": source})
    write_results(results_path, rows)
    return len(counts), sorted(set(skipped))


def main(argv):
    args = argv[1:]
    options = {}
    for flag in ("--source", "--target", "--date"):
        if flag in args:
            at = args.index(flag)
            if at + 1 >= len(args):
                fail("%s needs a value" % flag)
            options[flag] = args[at + 1]
            del args[at:at + 2]
    if len(args) != 3 or "--source" not in options or "--target" not in options:
        print(__doc__)
        return 2
    run_date = options.get("--date", date.today().isoformat())
    if not re.match(r"^\d{4}-\d{2}-\d{2}$", run_date):
        fail("--date is YYYY-MM-DD")
    lines, skipped = add_batch(args[0], args[1], args[2], options["--source"], options["--target"], run_date)
    print("%s: batch %s, %d line(s)" % (args[0], options["--source"], lines))
    if skipped:
        print("left out (no content key): %s" % ", ".join(skipped))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
