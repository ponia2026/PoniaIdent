#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Reference L3 sampler side: record real-run results locally, export them as batches.

This is the behaviour a sampler app (PoniaMDM and others) is expected to copy. It never talks to
a network: results are written to a local queue first, and a batch file is only produced on
request, so nothing is lost when the app closes or the user changes their mind. Uploading is a
later step that only copies an exported batch. The rules a batch must follow live in
l3_contract.py (and schema/l3-report-v1.json); this file only fills them in.

Identity (docs/19 section 6): a person is `user_id` + `user_token` in identity.json, shared by
every Ponia product on the machine (%APPDATA%\\Ponia\\identity.json on Windows,
$XDG_CONFIG_HOME/ponia/identity.json elsewhere; --identity overrides it). A machine is
`install_id`, kept in the app's own state folder. Both are pure random; nothing is derived from
hardware. `user_token` is never put in a batch: it only proves a withdrawal.

Usage:
  l3_client_reference.py --state DIR [--identity FILE] init [--reset-install] [--reset-identity]
  l3_client_reference.py --state DIR record --identify-json FILE [--archive PATH] --core fbneo \
                         --core-file PATH --result ok [--fail-stage load] [--first-frame-ms 812] \
                         [--frames 3600] [--core-build 1.0.0.03] [--bios-state ok] \
                         [--device-cpu i7-12700 --device-gpu RTX3060 --device-os Win11 --device-ram-gb 32] \
                         [--app PoniaMDM/0.9.1]
  l3_client_reference.py --state DIR [--identity FILE] export --out batch.json.gz --platform windows \
                         [--consent-commercial] [--consent-device] [--locale zh-Hant] [--force]
  l3_client_reference.py validate FILE [FILE ...]

`--identify-json` is the output of `poniaident identify <archive> --json` (or `scan --json`; then
`--archive` names the one archive this run was for). Its `l3_key` names the romset, hash and hash
algorithm to report under. An archive with an empty key (nothing identified, a bios, no real set
name) is not recorded at all.

Device specs are kept in the local queue and only leave it when the batch is exported with
--consent-device (box 3); otherwise the field is removed from every report.
"""
import argparse
import base64
import datetime
import gzip
import hashlib
import json
import os
import secrets
import sys
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from l3_contract import (MAX_BATCH_BYTES, MAX_REPORTS, ROMSET_RE, SCHEMA, USER_RE,  # noqa: E402
                         BatchError, batch_problems, device_problems, read_batch, report_problems,
                         schema_problems)

CROCKFORD = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
BATCH_SUFFIX = ".json.gz"


class Refusal(Exception):
    """A request this tool will not carry out, with the reason to show."""


# ---- local state -------------------------------------------------------------------------------

def state_paths(state):
    return (os.path.join(state, "install.json"), os.path.join(state, "queue.jsonl"),
            os.path.join(state, "exported.jsonl"))


def default_identity_path():
    if os.name == "nt" and os.environ.get("APPDATA"):
        return os.path.join(os.environ["APPDATA"], "Ponia", "identity.json")
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.join(os.path.expanduser("~"), ".config")
    return os.path.join(base, "ponia", "identity.json")


def now_local():
    return datetime.datetime.now().astimezone().replace(microsecond=0).isoformat()


def new_user_id():
    """'u_' plus 26 Crockford Base32 characters of 128 random bits (the top two bits are zero)."""
    value = int.from_bytes(secrets.token_bytes(16), "big")
    chars = []
    for _ in range(26):
        chars.append(CROCKFORD[value & 31])
        value >>= 5
    return "u_" + "".join(reversed(chars))


def new_identity():
    return {
        "user_id": new_user_id(),
        "user_token": base64.urlsafe_b64encode(secrets.token_bytes(32)).rstrip(b"=").decode("ascii"),
        "created_at": now_local(),
    }


def write_json(path, value):
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    temporary = path + ".tmp"
    with open(temporary, "w", encoding="utf-8") as handle:
        json.dump(value, handle)
    os.replace(temporary, path)


def load_identity(path, create=False):
    """The person: user_id and user_token. Created once, then shared by every Ponia product."""
    if os.path.exists(path):
        try:
            with open(path, encoding="utf-8") as handle:
                identity = json.load(handle)
        except (OSError, ValueError) as error:
            raise Refusal("identity file %s cannot be read (%s); reset it with init --reset-identity" % (path, error))
        if not USER_RE.match(identity.get("user_id", "")) or not identity.get("user_token"):
            raise Refusal("identity file %s is damaged; reset it with init --reset-identity" % path)
        return identity, False
    if not create:
        raise Refusal("no identity at %s: run init first" % path)
    identity = new_identity()
    write_json(path, identity)
    return identity, True


def load_install(state):
    install_path, _, _ = state_paths(state)
    try:
        with open(install_path, encoding="utf-8") as handle:
            return json.load(handle)["install_id"]
    except FileNotFoundError:
        raise Refusal("no install at %s: run init first" % install_path)
    except (OSError, ValueError, KeyError) as error:
        raise Refusal("install file %s is damaged (%s); run init --reset-install" % (install_path, error))


def core_hash_of(path):
    if not path or not os.path.isfile(path):
        return ""
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()[:16]


# ---- commands ----------------------------------------------------------------------------------

def command_init(args):
    if args.reset_identity and os.path.exists(args.identity):
        # A new person. The old pair is kept so the user can still withdraw what it uploaded.
        old, _ = load_identity(args.identity)
        identity = new_identity()
        identity["previous"] = old.get("previous", []) + [
            {"user_id": old["user_id"], "user_token": old["user_token"], "retired_at": now_local()}]
        write_json(args.identity, identity)
        print("new person %s; the previous one is kept for withdrawal (%s)" % (identity["user_id"], args.identity))
    else:
        identity, created = load_identity(args.identity, create=True)
        print("%s person %s (%s)" % ("new" if created else "existing", identity["user_id"], args.identity))

    os.makedirs(args.state, exist_ok=True)
    install_path, _, _ = state_paths(args.state)
    if os.path.exists(install_path) and not args.reset_install:
        print("install already set up: %s (use --reset-install for a new install id)" % load_install(args.state))
        return 0
    write_json(install_path, {"install_id": str(uuid.uuid4())})
    print("new install id written to " + install_path)
    return 0


def pick_archive(identified, wanted):
    archives = identified["archives"] if isinstance(identified, dict) and "archives" in identified else [identified]
    if wanted:
        matches = [a for a in archives if a.get("path") == wanted or os.path.basename(a.get("path", "")) == wanted]
        if len(matches) != 1:
            raise Refusal("--archive %s matches %d archives in the file" % (wanted, len(matches)))
        return matches[0]
    if len(archives) != 1:
        # One run is one archive on one core; its result cannot be copied to a whole folder.
        raise Refusal("the file holds %d archives; name the one this run was for with --archive" % len(archives))
    return archives[0]


def command_record(args):
    try:
        with open(args.identify_json, encoding="utf-8") as handle:
            identified = json.load(handle)
    except (OSError, ValueError) as error:
        raise Refusal("cannot read %s (%s)" % (args.identify_json, error))
    archive = pick_archive(identified, args.archive)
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
    device = {k: v for k, v in {"cpu": args.device_cpu, "gpu": args.device_gpu, "os": args.device_os,
                                "ram_gb": args.device_ram_gb}.items() if v is not None}
    if device:
        problems = device_problems(device)
        if problems:
            raise Refusal("not recorded: " + "; ".join(problems))
        report["device"] = device  # stays local unless the export has device consent
    problems = report_problems(report, consent_device=True)
    if problems:
        raise Refusal("not recorded: " + "; ".join(problems))
    _, queue_path, _ = state_paths(args.state)
    os.makedirs(args.state, exist_ok=True)
    with open(queue_path, "a", encoding="utf-8") as handle:  # local first: written before anything else
        handle.write(json.dumps(report, ensure_ascii=False) + "\n")
    print("recorded %s %s on %s: %s" % (report["romset"], report["crc_set_hash"], report["core"], report["result"]))
    return 0


def batch_paths(out, count):
    """The file names of `count` batches. `out` must end with .json.gz, so a split can never collide."""
    if not out.endswith(BATCH_SUFFIX):
        raise Refusal("--out must end with %s (got %s)" % (BATCH_SUFFIX, out))
    if count == 1:
        return [out]
    stem = out[:-len(BATCH_SUFFIX)]
    return ["%s-%d%s" % (stem, n + 1, BATCH_SUFFIX) for n in range(count)]


def command_export(args):
    _, queue_path, exported_path = state_paths(args.state)
    done = set()
    if os.path.exists(exported_path):
        with open(exported_path, encoding="utf-8") as handle:
            done = {line.strip() for line in handle if line.strip()}
    pending = []
    if os.path.exists(queue_path):
        with open(queue_path, encoding="utf-8") as handle:
            for number, line in enumerate(handle, 1):
                if not line.strip():
                    continue
                try:
                    report = json.loads(line)
                except ValueError:
                    raise Refusal("%s line %d is damaged; nothing was exported" % (queue_path, number))
                if report["report_id"] not in done:
                    pending.append(report)
    if not pending:
        print("nothing to export")
        return 0
    pending.sort(key=lambda r: r["observed_at"])  # oldest first

    client = {"app": args.app, "platform": args.platform}
    if args.locale:
        client["locale"] = args.locale
    # Consent is what the boxes say now, at upload: every report of this export goes under it, and
    # it is final for them (see schema/README.md, "Consent is fixed at upload").
    consent = {"upload": True, "device": bool(args.consent_device), "commercial": bool(args.consent_commercial)}
    if not consent["device"]:
        pending = [{k: v for k, v in r.items() if k != "device"} for r in pending]  # box 3 off: no field at all
    install_id = load_install(args.state)
    user_id = load_identity(args.identity)[0]["user_id"]

    chunks = [pending[i:i + MAX_REPORTS] for i in range(0, len(pending), MAX_REPORTS)]
    paths = batch_paths(args.out, len(chunks))
    existing = [p for p in paths if os.path.exists(p)]
    if existing and not args.force:
        raise Refusal("not overwriting %s (an exported batch may not be uploaded yet); use --force"
                      % ", ".join(existing))

    # Build and check every batch first: nothing is written unless all of them are valid.
    payloads = []
    for chunk in chunks:
        batch = {"schema": SCHEMA, "batch_id": str(uuid.uuid4()), "user_id": user_id, "install_id": install_id,
                 "client": client, "consent": consent, "reports": chunk}
        problems = batch_problems(batch) + schema_problems(batch)
        if problems:
            raise Refusal("batch not written: " + "; ".join(problems[:5]))
        data = gzip.compress(json.dumps(batch, ensure_ascii=False).encode("utf-8"))
        if len(data) > MAX_BATCH_BYTES:
            raise Refusal("a batch is over %d bytes after gzip; nothing was exported" % MAX_BATCH_BYTES)
        payloads.append(data)

    # A report counts as exported only after its batch file is completely on disk.
    for path, data, chunk in zip(paths, payloads, chunks):
        temporary = path + ".tmp"
        with open(temporary, "wb") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temporary, path)
        with open(exported_path, "a", encoding="utf-8") as handle:
            for report in chunk:
                handle.write(report["report_id"] + "\n")
    print("exported %d reports to %s (%s commercial use)"
          % (len(pending), ", ".join(paths), "allowing" if consent["commercial"] else "not allowing"))
    return 0


def command_validate(args):
    bad = 0
    for path in args.files:
        try:
            batch = read_batch(path)
        except BatchError as error:
            bad += 1
            print(str(error))
            continue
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
    p.add_argument("--reset-install", action="store_true", help="a new install_id for this app")
    p.add_argument("--reset-identity", action="store_true",
                   help="a new person (user_id and user_token); the old pair is kept for withdrawal")
    p = sub.add_parser("record")
    p.add_argument("--identify-json", required=True)
    p.add_argument("--archive", help="which archive of the file this run was for (path or file name)")
    p.add_argument("--core", required=True)
    p.add_argument("--core-file", default="")
    p.add_argument("--core-build")
    p.add_argument("--result", required=True, choices=["ok", "partial", "fail"])
    p.add_argument("--fail-stage", choices=["load", "core_init", "driver", "video", "timeout"])
    p.add_argument("--first-frame-ms", type=int)
    p.add_argument("--frames", type=int)
    p.add_argument("--archive-kind", choices=["zip", "7z", "chd", "folder"])
    p.add_argument("--bios-state", choices=["ok", "missing", "partial"])
    p.add_argument("--device-cpu")
    p.add_argument("--device-gpu")
    p.add_argument("--device-os")
    p.add_argument("--device-ram-gb", type=int)
    p.add_argument("--app", default="PoniaIdentCLI/1.0.0")
    p = sub.add_parser("export")
    p.add_argument("--out", required=True, help="batch file name, ending with " + BATCH_SUFFIX)
    p.add_argument("--platform", required=True, choices=["windows", "linux", "macos", "android"])
    p.add_argument("--locale")
    p.add_argument("--app", default="PoniaIdentCLI/1.0.0")
    p.add_argument("--consent-commercial", action="store_true")
    p.add_argument("--consent-device", action="store_true")
    p.add_argument("--force", action="store_true", help="overwrite batch files that already exist")
    p = sub.add_parser("validate")
    p.add_argument("files", nargs="+")

    args = parser.parse_args(argv[1:])
    if args.command != "validate" and not args.state:
        parser.error("--state is required for " + args.command)
    try:
        return {"init": command_init, "record": command_record, "export": command_export,
                "validate": command_validate}[args.command](args)
    except Refusal as refusal:
        print(str(refusal), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
