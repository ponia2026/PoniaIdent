#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Aggregates L3 report batches into the published l3_results.tsv, l3_results_rollup.tsv and MANIFEST.json.

usage: l3_aggregate.py --out DIR [--commercial-only] [--min-users 3] [--min-installs 3]
                       [--quarantine-min-reports 20] [--quarantine-window 600] BATCH [BATCH ...]

Each BATCH is either a sampler's exported batch file (.json or .json.gz) or a raw export of the
ingest side pulled by l3_pull.py (.jsonl or .jsonl.gz, schema/l3-export-v1.json). Batches that fail
validation go to the dead letter list in the manifest and are not counted; in an export, an invalid
line is dropped alone, and lines the ingest side quarantined are never counted. The rules are docs/17 section 7.2 to 7.4:

  * l3_results.tsv, the exact results. Key: (romset, crc_set_hash, hash_algo, core). The core
    binary is not part of the key: every rebuild and every ABI has its own binary, and each of
    them would never reach the threshold alone. It is reported instead as `builds` (distinct
    non-empty core_hash values behind the row) and `trusted` (1 when at least one sampler could
    read its core binary). romset stays in the key: MAME style cores pick the machine by the set
    name, so two sets with the same roms are still different machines;
  * l3_results_rollup.tsv, what is left to say once a dat update changed the content key. Key:
    (romset, core), over every hash and both hash algorithms. It only answers "is there anything
    to look at": its verdict is never better than medium, and the engine uses it only when the
    exact file has no row for the key;
  * one vote per person in both files: each user_id's own ok share for the key is computed first
    (over all of that person's machines together), and ok_ratio is the mean over users. Only
    result == "ok" counts as ok; "partial" and "fail" do not;
  * a row is published only with at least --min-users distinct users AND --min-installs distinct
    installs;
  * verdict: ok_ratio >= 0.90 high, >= 0.50 medium, below fails (the same thresholds as the
    engine's l3_verdict_for). An untrusted row (no sampler read its core binary) is never high;
  * an install is quarantined (none of its reports count) when it sent at least
    --quarantine-min-reports reports that all carry the same observed_at second, or that all have
    the same result and all fall within --quarantine-window seconds. Many ok runs spread over days
    are what an honest player sends, so they are not suspicious on their own.

--commercial-only keeps only batches whose consent allows commercial use, for the data line a
commercial product may read.
"""
import argparse
import collections
import datetime
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from l3_contract import (SCHEMA, BatchError, batch_problems, export_line_problems, read_batch,  # noqa: E402
                         read_export, report_of)

COLUMNS = ["romset", "crc_set_hash", "hash_algo", "core", "verdict", "users", "installs", "ok_ratio",
           "builds", "trusted", "first_seen", "last_seen", "schema"]
ROLLUP_COLUMNS = ["romset", "core", "verdict", "users", "installs", "ok_ratio", "contents", "builds",
                  "trusted", "first_seen", "last_seen", "schema"]

# Written above the header of each published file and into MANIFEST.json. A content key is only a
# name in the vocabulary of one dat, so whoever reads these files has to know which dat they speak,
# and that the non-commercial one is theirs to supply. The engine skips '#' lines.
NOTICE = """\
# Ponia L3 aggregate. Rebuild with prototype/tools/l3_aggregate.py; do not edit by hand.
#
# crc_set_hash names a set in the vocabulary of one dat file. Which dat (name, version, hash) is in
# dat/MANIFEST.json; no dat is shipped with this file, and the operator obtains each of them.
# FBNeo's list is non-commercial: it is never distributed with this aggregate and must not be
# bundled into a paid product. Get it from your own FBNeo install (fbneo -listinfo).
#
# verdict: high / medium / fails. users counts people, installs counts machines. ok_ratio is the mean
# over people of each person's own share of ok runs; "partial" and "fail" both count as not ok.
# builds: distinct core binaries behind the row (0 = no sampler could read its core); trusted: 1 when
# builds > 0. An untrusted row is never high.
"""
ROLLUP_NOTICE = """\
# Rollup: every content version of a set on a core, for when a dat update changed the exact key.
# It says whether there is anything to look at, not what this content does: never better than medium.
"""
NOTICES = [
    "crc_set_hash names a set in the vocabulary of a dat file the operator supplies; no dat is "
    "shipped with this aggregate.",
    "FBNeo's dat is non-commercial (licenses/FBNeo-license.txt): it is never distributed here, and "
    "a paid product must read its user's own file instead of bundling one.",
]


def verdict_for(ok_ratio, trusted, ceiling="high"):
    if ok_ratio >= 0.90 and trusted and ceiling == "high":
        return "high"
    if ok_ratio >= 0.50:
        return "medium"
    return "fails"


def parse_time(text):
    return datetime.datetime.fromisoformat(text.replace("Z", "+00:00"))


class Tally:
    """The votes behind one published row."""

    def __init__(self):
        self.by_user = collections.defaultdict(lambda: [0, 0])  # user -> [ok runs, all runs]
        self.installs = set()
        self.builds = set()
        self.contents = set()
        self.first = None
        self.last = None

    def add(self, user_id, install_id, report):
        counts = self.by_user[user_id]
        counts[1] += 1
        if report["result"] == "ok":
            counts[0] += 1
        self.installs.add(install_id)
        if report["core_hash"]:
            self.builds.add(report["core_hash"])
        self.contents.add((report["hash_algo"], report["crc_set_hash"]))
        day = report["observed_at"][:10]
        self.first = day if self.first is None else min(self.first, day)
        self.last = day if self.last is None else max(self.last, day)

    def ok_ratio(self):
        return sum(ok / total for ok, total in self.by_user.values()) / len(self.by_user)


def quarantined(entries, min_reports, window_seconds):
    """Reports of one install that look machine made rather than played."""
    if len(entries) < min_reports:
        return False
    stamps = [r["observed_at"] for _, r in entries]
    if len(set(stamps)) == 1:
        return True
    if len({r["result"] for _, r in entries}) != 1:
        return False
    times = [parse_time(s) for s in stamps]
    return (max(times) - min(times)).total_seconds() < window_seconds


def aggregate(batches, min_users=3, min_installs=3, commercial_only=False,
              quarantine_min_reports=20, quarantine_window=600, exclude_users=()):
    """batches: [(name, batch dict, export lines list, or BatchError)]. Returns (rows, rollup_rows, manifest).

    A batch is what a sampler exported; export lines are what the ingest side stored (GET
    /v1/export). Both go through the same rules: report_id is unique across all of them.
    """
    dead = []
    seen_reports = set()
    by_install = collections.defaultdict(list)  # install_id -> [(user_id, report)]
    used = 0
    export_lines = export_invalid = server_quarantined = 0
    received = []
    for name, batch in batches:
        if isinstance(batch, BatchError):
            dead.append({"file": name, "reason": str(batch)})
            continue
        if isinstance(batch, list):  # export lines: each one judged on its own
            used += 1
            for line in batch:
                export_lines += 1
                if export_line_problems(line):
                    export_invalid += 1
                    continue
                if line["state"] != "accepted":  # the ingest side already set it aside
                    server_quarantined += 1
                    continue
                if commercial_only and not line["consent_commercial"]:
                    continue
                if line["report_id"] in seen_reports:
                    continue
                seen_reports.add(line["report_id"])
                received.append(line["received_at"][:10])
                by_install[line["install_id"]].append((line["user_id"], report_of(line)))
            continue
        problems = batch_problems(batch)
        if problems:
            dead.append({"file": name, "reason": "; ".join(problems[:5])})
            continue
        if commercial_only and not batch["consent"]["commercial"]:
            continue
        used += 1
        for report in batch["reports"]:
            if report["report_id"] in seen_reports:  # a resent batch never counts twice
                continue
            seen_reports.add(report["report_id"])
            by_install[batch["install_id"]].append((batch["user_id"], report))

    held = 0
    for install_id in list(by_install):
        if quarantined(by_install[install_id], quarantine_min_reports, quarantine_window):
            held += 1
            del by_install[install_id]

    excluded = set(exclude_users)
    excluded_reports = 0
    exact = collections.defaultdict(Tally)
    rollup = collections.defaultdict(Tally)
    users_all = set()
    for install_id, entries in by_install.items():
        for user_id, r in entries:
            if user_id in excluded:  # our own test identities never vote
                excluded_reports += 1
                continue
            users_all.add(user_id)
            exact[(r["romset"], r["crc_set_hash"], r["hash_algo"], r["core"])].add(user_id, install_id, r)
            rollup[(r["romset"], r["core"])].add(user_id, install_id, r)

    def publish(tallies, ceiling):
        rows, held_back = [], 0
        for key, tally in tallies.items():
            if len(tally.by_user) < min_users or len(tally.installs) < min_installs:
                held_back += 1
                continue
            ratio = tally.ok_ratio()
            trusted = bool(tally.builds)
            rows.append((key, tally, verdict_for(ratio, trusted, ceiling), ratio, trusted))
        rows.sort(key=lambda row: row[0])
        return rows, held_back

    exact_rows, exact_held = publish(exact, "high")
    rollup_rows, rollup_held = publish(rollup, "medium")

    out_exact = [list(key) + [verdict, str(len(t.by_user)), str(len(t.installs)), "%.4f" % ratio,
                              str(len(t.builds)), "1" if trusted else "0", t.first, t.last, SCHEMA]
                 for key, t, verdict, ratio, trusted in exact_rows]
    out_rollup = [list(key) + [verdict, str(len(t.by_user)), str(len(t.installs)), "%.4f" % ratio,
                               str(len(t.contents)), str(len(t.builds)), "1" if trusted else "0",
                               t.first, t.last, SCHEMA]
                  for key, t, verdict, ratio, trusted in rollup_rows]

    manifest = {
        "generated": datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0).isoformat(),
        "schema": SCHEMA,
        "notices": NOTICES,
        "commercial_only": commercial_only,
        "excluded_users": len(excluded),
        "min_users": min_users,
        "min_installs": min_installs,
        "quarantine": {"min_reports": quarantine_min_reports, "window_seconds": quarantine_window},
        "batches_read": len(batches),
        "batches_used": used,
        "users": len(users_all),
        "installs": len(by_install),
        "installs_quarantined": held,
        "reports": sum(len(e) for e in by_install.values()) - excluded_reports,
        "reports_excluded": excluded_reports,
        "keys_published": len(out_exact),
        "keys_held_back": exact_held,
        "keys_untrusted": sum(1 for row in out_exact if row[9] == "0"),
        "romsets_published": len({row[0] for row in out_exact}),
        "verdicts": dict(collections.Counter(row[4] for row in out_exact)),
        "rollup_published": len(out_rollup),
        "rollup_held_back": rollup_held,
        "export_lines": export_lines,
        "export_lines_invalid": export_invalid,
        "export_lines_quarantined_by_server": server_quarantined,
        # The days of server data behind this aggregate. Without a long term private store the
        # ingest side keeps 90 days, so this is a sliding window, not all time.
        "received_window": {"first": min(received), "last": max(received)} if received else None,
        "partial": False,
        "dead_letter": dead,
    }
    return out_exact, out_rollup, manifest


def write_table(path, notice, columns, rows):
    temporary = path + ".tmp"
    with open(temporary, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(notice)
        handle.write("\t".join(columns) + "\n")
        for row in rows:
            handle.write("\t".join(row) + "\n")
    os.replace(temporary, path)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", required=True)
    parser.add_argument("--min-users", type=int, default=3)
    parser.add_argument("--min-installs", type=int, default=3)
    parser.add_argument("--quarantine-min-reports", type=int, default=20)
    parser.add_argument("--quarantine-window", type=int, default=600, help="seconds")
    parser.add_argument("--commercial-only", action="store_true")
    parser.add_argument("--exclude-user", action="append", default=[],
                        help="a user_id whose reports are left out (our own test identities); may be repeated")
    parser.add_argument("batches", nargs="+")
    args = parser.parse_args(argv[1:])

    batches = []
    for path in args.batches:
        name = os.path.basename(path)
        try:
            # .jsonl / .jsonl.gz: a raw export pulled by l3_pull.py; anything else: a sampler batch.
            is_export = name.endswith(".jsonl") or name.endswith(".jsonl.gz")
            batches.append((name, read_export(path) if is_export else read_batch(path)))
        except BatchError as error:
            batches.append((name, error))
    rows, rollup, manifest = aggregate(batches, args.min_users, args.min_installs, args.commercial_only,
                                       args.quarantine_min_reports, args.quarantine_window, args.exclude_user)

    os.makedirs(args.out, exist_ok=True)
    out_path = os.path.join(args.out, "l3_results.tsv")
    write_table(out_path, NOTICE, COLUMNS, rows)
    write_table(os.path.join(args.out, "l3_results_rollup.tsv"), NOTICE + ROLLUP_NOTICE, ROLLUP_COLUMNS, rollup)
    with open(os.path.join(args.out, "MANIFEST.json"), "w", encoding="utf-8", newline="\n") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")
    print("wrote %s: %d keys published, %d held back (under %d users or %d installs); rollup %d; "
          "%d dead letter batch(es)" % (out_path, len(rows), manifest["keys_held_back"], args.min_users,
                                        args.min_installs, len(rollup), len(manifest["dead_letter"])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
