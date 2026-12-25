#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Pulls the raw L3 export of the ingest side, one UTC day at a time.

usage: l3_pull.py --out DIR [--days 90 | --since YYYY-MM-DD [--until YYYY-MM-DD]]
                  [--base-url https://l3.ponia.org] [--revoked FILE]

Without a long term private store, the ingest side keeps raw reports for 90 days only, and this
tool takes them from there: GET <base-url>/v1/export?day=YYYY-MM-DD, answered with gzip JSON Lines
(schema/l3-export-v1.json). When the server has GET /v1/export/index, the days it lists are pulled
(older days it still holds included); otherwise every day of the range is asked for. Each line is
brought to the schema (normalize_export_line: nulls dropped, device_json read, received_at to
seconds, a missing consent_commercial taken as no consent) and each day is written to
DIR/raw-YYYY-MM-DD.jsonl.gz for l3_archive.py and l3_aggregate.py. The files hold user_id and
install_id: keep DIR private and delete it after use; never publish it.

The export token is read from the environment variable L3_EXPORT_TOKEN (never from the command line,
so it cannot end up in a log). The base URL may also come from L3_BASE_URL. Only counts are
printed, never an identifier.

Exit status: 0 pulled (some days may simply have no data), 3 not configured (no token), 2 the
server refused the token, 1 anything else failed. Standard library only.
"""
import argparse
import datetime
import gzip
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from l3_contract import export_line_problems, normalize_export_line  # noqa: E402

USER_AGENT = "PoniaIdent-l3-pull/1"
NOT_CONFIGURED, REFUSED, FAILED = 3, 2, 1


class Refused(Exception):
    pass


def days_between(since, until):
    day = since
    while day <= until:
        yield day
        day += datetime.timedelta(days=1)


def fetch_day(base_url, token, day, timeout, attempts=3):
    """The export of one day as bytes of JSON Lines, or None when the server has none."""
    url = "%s/v1/export?%s" % (base_url.rstrip("/"), urllib.parse.urlencode({"day": day.isoformat()}))
    request = urllib.request.Request(url, headers={
        "Authorization": "Bearer " + token, "Accept-Encoding": "gzip", "User-Agent": USER_AGENT})
    delay = 2
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=timeout) as response:
                if response.status == 204:
                    return None
                body = response.read()
                if body[:2] == b"\x1f\x8b":
                    body = gzip.decompress(body)
                return body
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return None  # nothing kept for that day (older than the retention, or no traffic)
            if error.code in (401, 403):
                raise Refused("the server refused the export token (HTTP %d)" % error.code)
            if error.code < 500 and error.code != 429:
                raise RuntimeError("HTTP %d for %s" % (error.code, day))
            reason = "HTTP %d" % error.code
        except (urllib.error.URLError, TimeoutError, OSError) as error:
            reason = str(getattr(error, "reason", error))
        if attempt + 1 < attempts:
            time.sleep(delay)
            delay *= 4
    raise RuntimeError("%s: gave up after %d attempts (%s)" % (day, attempts, reason))


def fetch_index(base_url, token, timeout):
    """The days the server holds (GET /v1/export/index), or None when it has no index."""
    request = urllib.request.Request(base_url.rstrip("/") + "/v1/export/index", headers={
        "Authorization": "Bearer " + token, "User-Agent": USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            listed = json.loads(response.read().decode("utf-8"))
    except urllib.error.HTTPError as error:
        if error.code == 404:
            return None
        if error.code in (401, 403):
            raise Refused("the server refused the export token (HTTP %d)" % error.code)
        raise RuntimeError("HTTP %d for the export index" % error.code)
    except (urllib.error.URLError, TimeoutError, OSError) as error:
        raise RuntimeError(str(getattr(error, "reason", error)))
    days = set()
    for entry in listed.get("days", []) if isinstance(listed, dict) else []:
        text = entry.get("day") if isinstance(entry, dict) else entry
        try:
            days.add(datetime.date.fromisoformat(text))
        except (TypeError, ValueError):
            continue
    return days


def fetch_revoked(base_url, token, timeout):
    """{"users": [...], "installs": [...]} of every withdrawal, or None when the server has no list."""
    request = urllib.request.Request(base_url.rstrip("/") + "/v1/revoked", headers={
        "Authorization": "Bearer " + token, "Accept-Encoding": "gzip", "User-Agent": USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            body = response.read()
    except urllib.error.HTTPError as error:
        if error.code == 404:
            return None
        if error.code in (401, 403):
            raise Refused("the server refused the export token (HTTP %d)" % error.code)
        raise RuntimeError("HTTP %d for the withdrawal list" % error.code)
    except (urllib.error.URLError, TimeoutError, OSError) as error:
        raise RuntimeError(str(getattr(error, "reason", error)))
    if body[:2] == b"\x1f\x8b":
        body = gzip.decompress(body)
    listed = json.loads(body.decode("utf-8"))
    if not isinstance(listed, dict) or not isinstance(listed.get("users"), list) or \
            not isinstance(listed.get("installs"), list):
        raise ValueError("the withdrawal list is not {\"users\": [...], \"installs\": [...]}")
    return {"users": [u for u in listed["users"] if isinstance(u, str)],
            "installs": [i for i in listed["installs"] if isinstance(i, str)]}


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", required=True)
    parser.add_argument("--days", type=int, default=90, help="the last N complete UTC days (default 90)")
    parser.add_argument("--since", help="first day, YYYY-MM-DD (instead of --days)")
    parser.add_argument("--until", help="last day, YYYY-MM-DD (default yesterday, UTC)")
    parser.add_argument("--base-url", default=os.environ.get("L3_BASE_URL", "https://l3.ponia.org"))
    parser.add_argument("--timeout", type=float, default=30.0)
    parser.add_argument("--revoked", help="also fetch GET /v1/revoked into this JSON file (for l3_archive.py)")
    args = parser.parse_args(argv[1:])

    token = os.environ.get("L3_EXPORT_TOKEN", "")
    if not token:
        print("L3_EXPORT_TOKEN is not set: nothing pulled", file=sys.stderr)
        return NOT_CONFIGURED

    today = datetime.datetime.now(datetime.timezone.utc).date()
    until = datetime.date.fromisoformat(args.until) if args.until else today - datetime.timedelta(days=1)
    if args.since:
        since = datetime.date.fromisoformat(args.since)
    else:
        since = until - datetime.timedelta(days=max(args.days, 1) - 1)

    os.makedirs(args.out, exist_ok=True)
    days_with_data = lines = bad = no_consent = 0
    try:
        # The index names every day the server still holds, including days past the usual window
        # that were never pulled (the server keeps those until they are); without one, ask each day.
        wanted = list(days_between(since, until))
        indexed = fetch_index(args.base_url, token, args.timeout)
        if indexed is not None:
            wanted = sorted(d for d in indexed if d <= until)
            backlog = [d for d in wanted if d < since]
            if backlog:
                print("the server still holds %d older day(s) never pulled; pulling them too" % len(backlog))
        for day in wanted:
            body = fetch_day(args.base_url, token, day, args.timeout)
            if not body:
                continue
            normalized = []
            for text in body.decode("utf-8").splitlines():
                if not text.strip():
                    continue
                try:
                    line, missing = normalize_export_line(json.loads(text))
                except ValueError:
                    bad += 1
                    continue
                no_consent += missing
                if export_line_problems(line):
                    bad += 1
                normalized.append(line)
            if not normalized:
                continue
            path = os.path.join(args.out, "raw-%s.jsonl.gz" % day.isoformat())
            temporary = path + ".tmp"
            with gzip.open(temporary, "wb") as handle:
                for line in normalized:
                    handle.write((json.dumps(line, ensure_ascii=False, sort_keys=True) + "\n").encode("utf-8"))
            os.replace(temporary, path)
            days_with_data += 1
            lines += len(normalized)
    except Refused as refused:
        print(str(refused), file=sys.stderr)
        return REFUSED
    except (RuntimeError, ValueError) as error:
        print("pull failed: %s" % error, file=sys.stderr)
        return FAILED

    if args.revoked:
        try:
            listed = fetch_revoked(args.base_url, token, args.timeout)
        except Refused as refused:
            print(str(refused), file=sys.stderr)
            return REFUSED
        except (RuntimeError, ValueError) as error:
            print("fetching the withdrawal list failed: %s" % error, file=sys.stderr)
            return FAILED
        if listed is None:
            print("the server has no withdrawal list (GET /v1/revoked): older archived reports are not filtered")
        else:
            temporary = args.revoked + ".tmp"
            with open(temporary, "w", encoding="utf-8") as handle:
                json.dump(listed, handle)
            os.replace(temporary, args.revoked)
            print("withdrawal list: %d person(s), %d machine(s)" % (len(listed["users"]), len(listed["installs"])))

    print("pulled %s..%s: %d day(s) with data, %d line(s), %d not valid (the aggregator drops them)"
          % (since, until, days_with_data, lines, bad))
    if no_consent:
        print("%d line(s) carried no consent_commercial and are kept out of the commercial data line" % no_consent)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
