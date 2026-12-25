#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Keeps the private month by month archive of raw L3 reports in step with the ingest side.

usage: l3_archive.py --archive DIR --pulled DIR --since YYYY-MM-DD --until YYYY-MM-DD
                     [--authoritative-days 85] [--revoked FILE] [--keep-months 12] [--today YYYY-MM-DD]

The ingest side holds raw reports for 90 days. To aggregate over longer than that, a private
repository keeps them as month files (DIR/raw-YYYY-MM.jsonl.gz) and this tool merges each day's pull
(l3_pull.py output, DIR/raw-YYYY-MM-DD.jsonl.gz) into them:

  * days pulled within the last --authoritative-days (counted back from --until) replace what the
    archive holds for them: the ingest side is the truth there, so a report withdrawn since the
    last pull disappears from the archive too. A day in that range with no pulled file has no
    report any more and is emptied;
  * older pulled days only add reports the archive does not have yet: near the end of the 90 day
    retention the ingest side may already have purged part of a day, which must not erase it here;
  * --revoked (a JSON file {"users": [...], "installs": [...]}, from GET /v1/revoked) removes every
    report of a withdrawn person or machine, however old;
  * reports received before the first day of the month --keep-months ago are dropped, and a month
    with nothing left is deleted: the privacy promise is twelve months of raw data, not more.

The files hold user_id and install_id. Only counts and month names are printed. Standard library only.
"""
import argparse
import datetime
import gzip
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from l3_contract import BatchError, read_export  # noqa: E402


def month_path(folder, month):
    return os.path.join(folder, "raw-%s.jsonl.gz" % month)


def write_lines(path, lines):
    temporary = path + ".tmp"
    with gzip.open(temporary, "wb") as handle:
        for line in sorted(lines, key=lambda l: (l["received_at"], l["report_id"])):
            handle.write((json.dumps(line, ensure_ascii=False, sort_keys=True) + "\n").encode("utf-8"))
    os.replace(temporary, path)


def months_back(day, count):
    """First day of the month `count` months before the month of `day`."""
    index = day.year * 12 + (day.month - 1) - count
    return datetime.date(index // 12, index % 12 + 1, 1)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--archive", required=True)
    parser.add_argument("--pulled", required=True)
    parser.add_argument("--since", required=True)
    parser.add_argument("--until", required=True)
    parser.add_argument("--authoritative-days", type=int, default=85)
    parser.add_argument("--revoked")
    parser.add_argument("--keep-months", type=int, default=12)
    parser.add_argument("--today", help="for tests; default today, UTC")
    args = parser.parse_args(argv[1:])

    since = datetime.date.fromisoformat(args.since)
    until = datetime.date.fromisoformat(args.until)
    authoritative_from = max(since, until - datetime.timedelta(days=args.authoritative_days - 1))
    today = datetime.date.fromisoformat(args.today) if args.today else datetime.datetime.now(datetime.timezone.utc).date()
    keep_from = months_back(today, args.keep_months - 1).isoformat()

    revoked_users, revoked_installs = set(), set()
    if args.revoked and os.path.exists(args.revoked):
        with open(args.revoked, encoding="utf-8") as handle:
            revoked = json.load(handle)
        revoked_users, revoked_installs = set(revoked.get("users", [])), set(revoked.get("installs", []))

    os.makedirs(args.archive, exist_ok=True)
    archive = {}  # month -> {report_id: line}
    for name in sorted(os.listdir(args.archive)):
        if name.startswith("raw-") and name.endswith(".jsonl.gz") and len(name) == len("raw-YYYY-MM.jsonl.gz"):
            try:
                lines = read_export(os.path.join(args.archive, name))
            except BatchError as error:
                print("archive file %s is damaged: %s" % (name, error), file=sys.stderr)
                return 1
            archive[name[4:11]] = {line["report_id"]: line for line in lines}
    before = {month: dict(lines) for month, lines in archive.items()}

    # Days the ingest side is the truth for: drop what the archive holds for them first.
    authoritative = set()
    day = authoritative_from
    while day <= until:
        authoritative.add(day.isoformat())
        day += datetime.timedelta(days=1)
    for lines in archive.values():
        for report_id in [rid for rid, line in lines.items() if line["received_at"][:10] in authoritative]:
            del lines[report_id]

    pulled_lines = 0
    for name in sorted(os.listdir(args.pulled)):
        if not (name.startswith("raw-") and name.endswith(".jsonl.gz")) or len(name) != len("raw-YYYY-MM-DD.jsonl.gz"):
            continue
        try:
            lines = read_export(os.path.join(args.pulled, name))
        except BatchError as error:
            print("pulled file %s is damaged: %s" % (name, error), file=sys.stderr)
            return 1
        for line in lines:
            if not isinstance(line, dict) or "report_id" not in line or "received_at" not in line:
                continue
            pulled_lines += 1
            month = archive.setdefault(line["received_at"][:7], {})
            month.setdefault(line["report_id"], line)  # an older day only adds what is missing

    withdrawn = expired = 0
    for month, lines in archive.items():
        for report_id in list(lines):
            line = lines[report_id]
            if line.get("user_id") in revoked_users or line.get("install_id") in revoked_installs:
                del lines[report_id]
                withdrawn += 1
            elif line["received_at"][:10] < keep_from:
                del lines[report_id]
                expired += 1

    written, removed = [], []
    for month in sorted(set(archive) | set(before)):
        lines = archive.get(month, {})
        if not lines:
            if month in before:
                os.remove(month_path(args.archive, month))
                removed.append(month)
            continue
        if before.get(month) != lines:
            write_lines(month_path(args.archive, month), lines.values())
            written.append(month)
    total = sum(len(lines) for lines in archive.values())
    print("archive: %d report(s) in %d month(s); pulled %d line(s); %d withdrawn, %d past %d months; "
          "written %s; removed %s" % (total, sum(1 for l in archive.values() if l), pulled_lines, withdrawn,
                                      expired, args.keep_months, ",".join(written) or "-", ",".join(removed) or "-"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
