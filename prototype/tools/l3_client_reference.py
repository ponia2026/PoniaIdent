#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Reference L3 sampler side: record real-run results locally, export them as batches.

This is the behaviour a sampler app (PoniaMDM and others) is expected to copy. It never talks to
a network: results are written to a local queue first, and a batch file is only produced on
request, so nothing is lost when the app closes or the user changes their mind. Uploading is a
later step that only copies an exported batch.

Identity (docs/19 section 6): a person is `user_id` + `user_token` in identity.json, shared by
every Ponia product on the machine (%APPDATA%\\Ponia\\identity.json on Windows,
$XDG_CONFIG_HOME/ponia/identity.json elsewhere; --identity overrides it). A machine is
`install_id`, kept in the app's own state folder. Both are pure random; nothing is derived from
hardware. `user_token` is never put in a batch: it only proves a withdrawal.

Usage:
  l3_client_reference.py --state DIR [--identity FILE] init
  l3_client_reference.py --state DIR record --identify-json FILE --core fbneo --core-file PATH \
                         --result ok [--fail-stage load] [--first-frame-ms 812] [--frames 3600] \
                         [--core-build 1.0.0.03] [--bios-state ok] [--app PoniaMDM/0.9.1]
  l3_client_reference.py --state DIR [--identity FILE] export --out batch.json.gz --platform windows \
                         [--consent-commercial] [--consent-device] [--locale zh-Hant]
  l3_client_reference.py validate FILE [FILE ...]

`--identify-json` is the output of `poniaident identify <archive> --json`; its `l3_key` names
the romset, hash and hash algorithm to report under. An archive with an empty key (nothing
identified, a bios, no real set name) is not recorded at all.

`validate` checks the same rules as schema/l3-report-v1.json with the standard library; when the
`jsonschema` package is installed it also checks the batch against the schema file itself, which
is the authority.
"""
import argparse
import base64
import datetime
import gzip
import hashlib
import json
import os
import re
import secrets
import sys
import uuid

SCHEMA = "poniaident.l3/1"
HASH_ALGOS = ("crc32-sorted-sha256-16@1", "crc32-archive-sorted-sha256-16@1")
MAX_REPORTS = 500
MAX_BATCH_BYTES = 256 * 1024

SCHEMA_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "schema", "l3-report-v1.json")
CROCKFORD = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

UUID_RE = re.compile(r"^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$")
USER_RE = re.compile(r"^u_[0-9A-HJKMNP-TV-Z]{26}$")
HEX16_RE = re.compile(r"^[0-9a-f]{16}$")
ROMSET_RE = re.compile(r"^[a-z0-9_]{1,64}$")
CORE_RE = re.compile(r"^[a-z0-9_]{1,40}$")
APP_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_.-]{0,31}/[0-9A-Za-z.+_-]{1,32}$")
TIME_RE = re.compile(r"^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}(Z|[+-][0-9]{2}:[0-9]{2})$")
LOCALE_RE = re.compile(r"^[A-Za-z]{2,3}(-[A-Za-z0-9]{2,8})*$")

REPORT_FIELDS = {
    "report_id", "observed_at", "romset", "crc_set_hash", "hash_algo", "core", "core_hash",
    "core_build", "result", "fail_stage", "first_frame_ms", "frames", "archive_kind",
    "romset_bytes", "bios_state", "device", "app",
}
REQUIRED_REPORT = ("report_id", "observed_at", "romset", "crc_set_hash", "hash_algo", "core",
                   "core_hash", "result", "app")


# ---- validation (mirrors schema/l3-report-v1.json; the schema file is the authority) ----------

def report_problems(report, consent_device):
    problems = []
    unknown = set(report) - REPORT_FIELDS
    if unknown:
        problems.append("unknown fields: " + ", ".join(sorted(unknown)))
    for field in REQUIRED_REPORT:
        if field not in report:
            problems.append("missing " + field)
    checks = [
        ("report_id", lambda v: isinstance(v, str) and UUID_RE.match(v)),
        ("observed_at", lambda v: isinstance(v, str) and TIME_RE.match(v)),
        ("romset", lambda v: isinstance(v, str) and ROMSET_RE.match(v)),
        ("crc_set_hash", lambda v: isinstance(v, str) and HEX16_RE.match(v)),
        ("hash_algo", lambda v: v in HASH_ALGOS),
        ("core", lambda v: isinstance(v, str) and CORE_RE.match(v)),
        ("core_hash", lambda v: v == "" or (isinstance(v, str) and HEX16_RE.match(v))),
        ("core_build", lambda v: isinstance(v, str) and len(v) <= 64),
        ("result", lambda v: v in ("ok", "partial", "fail")),
        ("fail_stage", lambda v: v in ("load", "core_init", "driver", "video", "timeout")),
        ("first_frame_ms", lambda v: isinstance(v, int) and not isinstance(v, bool) and 0 <= v <= 600000),
        ("frames", lambda v: isinstance(v, int) and not isinstance(v, bool) and 0 <= v <= 1000000),
        ("archive_kind", lambda v: v in ("zip", "7z", "chd", "folder")),
        ("romset_bytes", lambda v: isinstance(v, int) and not isinstance(v, bool) and 0 <= v <= 2 ** 53),
        ("bios_state", lambda v: v in ("ok", "missing", "partial")),
        ("app", lambda v: isinstance(v, str) and APP_RE.match(v)),
    ]
    for field, ok in checks:
        if field in report and not ok(report[field]):
            problems.append("bad " + field)
    if "device" in report:
        device = report["device"]
        if not consent_device:
            problems.append("device sent without device consent")
        elif not isinstance(device, dict) or set(device) - {"cpu", "gpu", "os", "ram_gb"}:
            problems.append("bad device")
        else:
            for field in ("cpu", "gpu", "os"):
                if field in device and not (isinstance(device[field], str) and len(device[field]) <= 64):
                    problems.append("bad device." + field)
            ram = device.get("ram_gb", 0)
            if not (isinstance(ram, int) and not isinstance(ram, bool) and 0 <= ram <= 4096):
                problems.append("bad device.ram_gb")
    return problems


def batch_problems(batch):
    problems = []
    if not isinstance(batch, dict):
        return ["a batch is a JSON object"]
    allowed = {"schema", "batch_id", "user_id", "install_id", "client", "consent", "reports"}
    if set(batch) - allowed:
        problems.append("unknown batch fields: " + ", ".join(sorted(set(batch) - allowed)))
    if batch.get("schema") != SCHEMA:
        problems.append("schema is not " + SCHEMA)
    for field in ("batch_id", "install_id"):
        if not (isinstance(batch.get(field), str) and UUID_RE.match(batch[field])):
            problems.append("bad " + field)
    if not (isinstance(batch.get("user_id"), str) and USER_RE.match(batch["user_id"])):
        problems.append("missing or bad user_id")
    client = batch.get("client")
    if not isinstance(client, dict) or set(client) - {"app", "platform", "locale"}:
        problems.append("bad client")
    else:
        if not (isinstance(client.get("app"), str) and APP_RE.match(client["app"])):
            problems.append("bad client.app")
        if client.get("platform") not in ("windows", "linux", "macos", "android"):
            problems.append("bad client.platform")
        if "locale" in client and not (isinstance(client["locale"], str) and LOCALE_RE.match(client["locale"])):
            problems.append("bad client.locale")
    consent = batch.get("consent")
    if not isinstance(consent, dict) or set(consent) != {"upload", "device", "commercial"} or \
            not all(isinstance(v, bool) for v in consent.values()):
        problems.append("bad consent")
        consent = {"device": False}
    elif consent["upload"] is not True:
        problems.append("consent.upload must be true: a batch is only ever made after box 1")
    reports = batch.get("reports")
    if not isinstance(reports, list) or not 1 <= len(reports) <= MAX_REPORTS:
        problems.append("reports must hold 1 to %d entries" % MAX_REPORTS)
        reports = []
    for index, report in enumerate(reports):
        if not isinstance(report, dict):
            problems.append("report %d is not an object" % index)
            continue
        for problem in report_problems(report, consent.get("device", False)):
            problems.append("report %d: %s" % (index, problem))
    return problems


# ---- local state -------------------------------------------------------------------------------

def schema_problems(batch):
    """Checks against the schema file itself when the jsonschema package is there; else []."""
    try:
        import jsonschema  # optional
    except ImportError:
        return []
    with open(SCHEMA_FILE, encoding="utf-8") as handle:
        schema = json.load(handle)
    validator = jsonschema.Draft202012Validator(schema)
    return ["schema: %s at /%s" % (e.message, "/".join(str(p) for p in e.path))
            for e in validator.iter_errors(batch)]


def state_paths(state):
    return (os.path.join(state, "install.json"), os.path.join(state, "queue.jsonl"),
            os.path.join(state, "exported.jsonl"))


def default_identity_path():
    if os.name == "nt" and os.environ.get("APPDATA"):
        return os.path.join(os.environ["APPDATA"], "Ponia", "identity.json")
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.join(os.path.expanduser("~"), ".config")
    return os.path.join(base, "ponia", "identity.json")


def new_user_id():
    """'u_' plus 26 Crockford Base32 characters of 128 random bits (the top two bits are zero)."""
    value = int.from_bytes(secrets.token_bytes(16), "big")
    chars = []
    for _ in range(26):
        chars.append(CROCKFORD[value & 31])
        value >>= 5
    return "u_" + "".join(reversed(chars))


def load_identity(path, create=False):
    """The person: user_id and user_token. Created once, then shared by every Ponia product."""
    if os.path.exists(path):
        with open(path, encoding="utf-8") as handle:
            identity = json.load(handle)
        if not USER_RE.match(identity.get("user_id", "")) or not identity.get("user_token"):
            raise SystemExit("identity file %s is damaged; reset it from the app" % path)
        return identity, False
    if not create:
        raise SystemExit("no identity at %s: run init first" % path)
    identity = {
        "user_id": new_user_id(),
        "user_token": base64.urlsafe_b64encode(secrets.token_bytes(32)).rstrip(b"=").decode("ascii"),
        "created_at": now_local(),
    }
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with open(path, "w", encoding="utf-8") as handle:
        json.dump(identity, handle)
    return identity, True


def load_install(state):
    install_path, _, _ = state_paths(state)
    with open(install_path, encoding="utf-8") as handle:
        return json.load(handle)["install_id"]


def core_hash_of(path):
    if not path or not os.path.isfile(path):
        return ""
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()[:16]


def now_local():
    return datetime.datetime.now().astimezone().replace(microsecond=0).isoformat()


def command_init(args):
    identity, created = load_identity(args.identity, create=True)
    print("%s person %s (%s)" % ("new" if created else "existing", identity["user_id"], args.identity))
    os.makedirs(args.state, exist_ok=True)
    install_path, _, _ = state_paths(args.state)
    if os.path.exists(install_path) and not args.reset:
        print("install already set up: %s (use --reset for a new install id)" % load_install(args.state))
        return 0
    with open(install_path, "w", encoding="utf-8") as handle:
        json.dump({"install_id": str(uuid.uuid4())}, handle)
    print("new install id written to " + install_path)
    return 0


def command_record(args):
    with open(args.identify_json, encoding="utf-8") as handle:
        identified = json.load(handle)
    archive = identified["archives"][0] if "archives" in identified else identified
    key = archive.get("l3_key") or {}
    if not key.get("hash") or not ROMSET_RE.match(key.get("romset", "")):
        # Nothing identified, a bios, or no real set name: such a sample is never sent.
        print("this archive has no content key: nothing to report", file=sys.stderr)
        return 1
    report = {
        "report_id": str(uuid.uuid4()),
        "observed_at": now_local(),
        "romset": key["romset"],
        "crc_set_hash": key["hash"],
        "hash_algo": key["hash_algo"],
        "core": args.core,
        "core_hash": core_hash_of(args.core_file),
        "result": args.result,
        "app": args.app,
    }
    optional = {
        "core_build": args.core_build, "fail_stage": args.fail_stage,
        "first_frame_ms": args.first_frame_ms, "frames": args.frames,
        "archive_kind": args.archive_kind, "bios_state": args.bios_state,
    }
    report.update({k: v for k, v in optional.items() if v is not None})
    problems = report_problems(report, consent_device=False)
    if problems:
        print("not recorded: " + "; ".join(problems), file=sys.stderr)
        return 1
    _, queue_path, _ = state_paths(args.state)
    with open(queue_path, "a", encoding="utf-8") as handle:  # local first: written before anything else
        handle.write(json.dumps(report, ensure_ascii=False) + "\n")
    print("recorded %s %s on %s: %s" % (report["romset"], report["crc_set_hash"], report["core"], report["result"]))
    return 0


def command_export(args):
    _, queue_path, exported_path = state_paths(args.state)
    done = set()
    if os.path.exists(exported_path):
        with open(exported_path, encoding="utf-8") as handle:
            done = {line.strip() for line in handle if line.strip()}
    pending = []
    if os.path.exists(queue_path):
        with open(queue_path, encoding="utf-8") as handle:
            for line in handle:
                if line.strip():
                    report = json.loads(line)
                    if report["report_id"] not in done:
                        pending.append(report)
    if not pending:
        print("nothing to export")
        return 0
    pending.sort(key=lambda r: r["observed_at"])  # oldest first

    client = {"app": args.app, "platform": args.platform}
    if args.locale:
        client["locale"] = args.locale
    consent = {"upload": True, "device": bool(args.consent_device), "commercial": bool(args.consent_commercial)}
    install_id = load_install(args.state)
    user_id = load_identity(args.identity)[0]["user_id"]

    written = []
    for start in range(0, len(pending), MAX_REPORTS):
        chunk = pending[start:start + MAX_REPORTS]
        batch = {"schema": SCHEMA, "batch_id": str(uuid.uuid4()), "user_id": user_id, "install_id": install_id,
                 "client": client, "consent": consent, "reports": chunk}
        problems = batch_problems(batch) + schema_problems(batch)
        if problems:
            print("batch not written: " + "; ".join(problems[:5]), file=sys.stderr)
            return 1
        data = gzip.compress(json.dumps(batch, ensure_ascii=False).encode("utf-8"))
        if len(data) > MAX_BATCH_BYTES:
            print("batch over %d bytes after gzip; export fewer reports at a time" % MAX_BATCH_BYTES, file=sys.stderr)
            return 1
        out = args.out if len(pending) <= MAX_REPORTS else args.out.replace(".json.gz", "-%d.json.gz" % (start // MAX_REPORTS + 1))
        with open(out, "wb") as handle:
            handle.write(data)
        written.append(out)
        with open(exported_path, "a", encoding="utf-8") as handle:
            for report in chunk:
                handle.write(report["report_id"] + "\n")
    print("exported %d reports to %s" % (len(pending), ", ".join(written)))
    return 0


def read_batch(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if data[:2] == b"\x1f\x8b":
        data = gzip.decompress(data)
    return json.loads(data.decode("utf-8"))


def command_validate(args):
    bad = 0
    for path in args.files:
        batch = read_batch(path)
        problems = batch_problems(batch) + schema_problems(batch)
        if problems:
            bad += 1
            print("%s: %d problem(s): %s" % (path, len(problems), "; ".join(problems[:5])))
        else:
            print("%s: ok" % path)
    return 1 if bad else 0


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--state", help="the app's own folder: install.json, queue.jsonl and exported.jsonl")
    parser.add_argument("--identity", default=default_identity_path(),
                        help="identity.json shared by every Ponia product (default: %(default)s)")
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("init")
    p.add_argument("--reset", action="store_true")
    p = sub.add_parser("record")
    p.add_argument("--identify-json", required=True)
    p.add_argument("--core", required=True)
    p.add_argument("--core-file", default="")
    p.add_argument("--core-build")
    p.add_argument("--result", required=True, choices=["ok", "partial", "fail"])
    p.add_argument("--fail-stage", choices=["load", "core_init", "driver", "video", "timeout"])
    p.add_argument("--first-frame-ms", type=int)
    p.add_argument("--frames", type=int)
    p.add_argument("--archive-kind", choices=["zip", "7z", "chd", "folder"])
    p.add_argument("--bios-state", choices=["ok", "missing", "partial"])
    p.add_argument("--app", default="PoniaIdentCLI/1.0.0")
    p = sub.add_parser("export")
    p.add_argument("--out", required=True)
    p.add_argument("--platform", required=True, choices=["windows", "linux", "macos", "android"])
    p.add_argument("--locale")
    p.add_argument("--app", default="PoniaIdentCLI/1.0.0")
    p.add_argument("--consent-commercial", action="store_true")
    p.add_argument("--consent-device", action="store_true")
    p = sub.add_parser("validate")
    p.add_argument("files", nargs="+")

    args = parser.parse_args(argv[1:])
    if args.command != "validate" and not args.state:
        parser.error("--state is required for " + args.command)
    return {"init": command_init, "record": command_record, "export": command_export,
            "validate": command_validate}[args.command](args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
