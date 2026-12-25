#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Aggregates L3 report batches into the published l3_results.tsv and its MANIFEST.json.

usage: l3_aggregate.py --out DIR [--commercial-only] [--min-users 3] [--min-installs 3] BATCH [BATCH ...]

Each BATCH is an exported batch file (.json or .json.gz). Batches that fail validation go to the
dead letter list in the manifest and are not counted. The key of a result is
(romset, crc_set_hash, hash_algo, core, core_hash). The rules are docs/17 section 7.2 and 7.2.1:

  * one vote per person: each user_id's own ok ratio for the key is computed first (over all of
    that person's machines together), and the key's ok_ratio is the mean over users. Only
    result == "ok" counts as ok; "partial" and "fail" do not;
  * a key is published only with at least --min-users distinct users AND --min-installs distinct
    installs: people stop one person re-running a game, installs stop one person with several
    machines filling the threshold alone;
  * verdict: ok_ratio >= 0.90 high, >= 0.50 medium, below fails (the same thresholds as the
    engine's l3_verdict_for). A key whose core_hash is empty comes from samplers that could not
    read their core binary: it is published, but never as high;
  * an install is quarantined (none of its reports count) when it sent at least 20 reports that
    are all ok or all fail, or whose reports all carry the same observed_at second.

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
from l3_client_reference import batch_problems, read_batch, SCHEMA  # noqa: E402

COLUMNS = ["romset", "crc_set_hash", "hash_algo", "core", "core_hash", "verdict", "users", "installs",
           "ok_ratio", "first_seen", "last_seen", "schema"]
QUARANTINE_MIN_REPORTS = 20


def verdict_for(ok_ratio, trusted):
    if ok_ratio >= 0.90:
        return "high" if trusted else "medium"
    if ok_ratio >= 0.50:
        return "medium"
    return "fails"


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", required=True)
    parser.add_argument("--min-users", type=int, default=3)
    parser.add_argument("--min-installs", type=int, default=3)
    parser.add_argument("--commercial-only", action="store_true")
    parser.add_argument("batches", nargs="+")
    args = parser.parse_args(argv[1:])

    dead = []
    seen_reports = set()
    by_install = collections.defaultdict(list)  # install_id -> [(user_id, report)]
    batches_used = 0
    for path in args.batches:
        try:
            batch = read_batch(path)
        except (OSError, ValueError) as error:
            dead.append({"file": os.path.basename(path), "reason": "unreadable: %s" % error})
            continue
        problems = batch_problems(batch)
        if problems:
            dead.append({"file": os.path.basename(path), "reason": "; ".join(problems[:5])})
            continue
        if args.commercial_only and not batch["consent"]["commercial"]:
            continue
        batches_used += 1
        for report in batch["reports"]:
            if report["report_id"] in seen_reports:  # a resent batch never counts twice
                continue
            seen_reports.add(report["report_id"])
            by_install[batch["install_id"]].append((batch["user_id"], report))

    quarantined = 0
    for install_id, entries in list(by_install.items()):
        results = {r["result"] for _, r in entries}
        seconds = {r["observed_at"] for _, r in entries}
        if len(entries) >= QUARANTINE_MIN_REPORTS and (results in ({"ok"}, {"fail"}) or len(seconds) == 1):
            quarantined += 1
            del by_install[install_id]

    # key -> user -> [ok runs, all runs]; key -> installs; key -> first / last seen
    runs = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0]))
    installs_of = collections.defaultdict(set)
    seen = {}
    users_all = set()
    for install_id, entries in by_install.items():
        for user_id, r in entries:
            users_all.add(user_id)
            key = (r["romset"], r["crc_set_hash"], r["hash_algo"], r["core"], r["core_hash"])
            counts = runs[key][user_id]
            counts[1] += 1
            if r["result"] == "ok":
                counts[0] += 1
            installs_of[key].add(install_id)
            day = r["observed_at"][:10]
            first, last = seen.get(key, (day, day))
            seen[key] = (min(first, day), max(last, day))

    rows = []
    held_back = 0
    for key, users in runs.items():
        installs = len(installs_of[key])
        if len(users) < args.min_users or installs < args.min_installs:
            held_back += 1
            continue
        ok_ratio = sum(ok / total for ok, total in users.values()) / len(users)
        first, last = seen[key]
        trusted = key[4] != ""
        rows.append(list(key) + [verdict_for(ok_ratio, trusted), str(len(users)), str(installs),
                                 "%.4f" % ok_ratio, first, last, SCHEMA])
    rows.sort()

    os.makedirs(args.out, exist_ok=True)
    out_path = os.path.join(args.out, "l3_results.tsv")
    with open(out_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\t".join(COLUMNS) + "\n")
        for row in rows:
            handle.write("\t".join(row) + "\n")

    manifest = {
        "generated": datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0).isoformat(),
        "schema": SCHEMA,
        "commercial_only": args.commercial_only,
        "min_users": args.min_users,
        "min_installs": args.min_installs,
        "batches_read": len(args.batches),
        "batches_used": batches_used,
        "users": len(users_all),
        "installs": len(by_install),
        "installs_quarantined": quarantined,
        "reports": sum(len(e) for e in by_install.values()),
        "keys_published": len(rows),
        "keys_held_back": held_back,
        "keys_untrusted_core": sum(1 for row in rows if row[4] == ""),
        "romsets_published": len({row[0] for row in rows}),
        "verdicts": dict(collections.Counter(row[5] for row in rows)),
        "partial": False,
        "dead_letter": dead,
    }
    with open(os.path.join(args.out, "MANIFEST.json"), "w", encoding="utf-8", newline="\n") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")
    print("wrote %s: %d keys published, %d held back (under %d users or %d installs), %d dead letter batch(es)"
          % (out_path, len(rows), held_back, args.min_users, args.min_installs, len(dead)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
