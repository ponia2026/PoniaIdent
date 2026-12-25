#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""The L3 report contract: constants and validators shared by every side.

The receiving side (the aggregator here, the ingest Worker later) owns these rules; samplers such
as l3_client_reference.py import them, never the other way round. The machine readable authority
is schema/l3-report-v1.json; the checks below mirror it with the standard library only, and
schema_problems() adds a check against the schema file itself when the jsonschema package is
installed. Only the Python standard library is required.
"""
import datetime
import gzip
import json
import os
import re

SCHEMA = "poniaident.l3/1"
SET_HASH_ALGO = "crc32-sorted-sha256-16@1"
ARCHIVE_HASH_ALGO = "crc32-archive-sorted-sha256-16@1"
HASH_ALGOS = (SET_HASH_ALGO, ARCHIVE_HASH_ALGO)
MAX_REPORTS = 500
MAX_BATCH_BYTES = 256 * 1024

SCHEMA_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "schema", "l3-report-v1.json")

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
DEVICE_FIELDS = {"cpu", "gpu", "os", "ram_gb"}


class BatchError(Exception):
    """A batch file that cannot be read as JSON at all."""


def _is_int(value, low, high):
    return isinstance(value, int) and not isinstance(value, bool) and low <= value <= high


def device_problems(device):
    if not isinstance(device, dict) or set(device) - DEVICE_FIELDS:
        return ["bad device"]
    problems = []
    for field in ("cpu", "gpu", "os"):
        if field in device and not (isinstance(device[field], str) and len(device[field]) <= 64):
            problems.append("bad device." + field)
    if "ram_gb" in device and not _is_int(device["ram_gb"], 0, 4096):
        problems.append("bad device.ram_gb")
    return problems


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
        ("first_frame_ms", lambda v: _is_int(v, 0, 600000)),
        ("frames", lambda v: _is_int(v, 0, 1000000)),
        ("archive_kind", lambda v: v in ("zip", "7z", "chd", "folder")),
        ("romset_bytes", lambda v: _is_int(v, 0, 2 ** 53)),
        ("bios_state", lambda v: v in ("ok", "missing", "partial")),
        ("app", lambda v: isinstance(v, str) and APP_RE.match(v)),
    ]
    for field, ok in checks:
        if field in report and not ok(report[field]):
            problems.append("bad " + field)
    if "device" in report:
        if not consent_device:
            problems.append("device sent without device consent")
        else:
            problems.extend(device_problems(report["device"]))
    return problems


def batch_problems(batch):
    if not isinstance(batch, dict):
        return ["a batch is a JSON object"]
    problems = []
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


def read_batch(path):
    """A batch file, plain or gzip. Raises BatchError for anything that is not JSON."""
    try:
        with open(path, "rb") as handle:
            data = handle.read()
        if data[:2] == b"\x1f\x8b":
            data = gzip.decompress(data)
        return json.loads(data.decode("utf-8"))
    except (OSError, EOFError, UnicodeDecodeError, ValueError) as error:
        raise BatchError("%s: not a readable batch (%s)" % (path, error)) from error


# ---- raw export (GET /v1/export, schema/l3-export-v1.json) -------------------------------------

EXPORT = "poniaident.l3-export/1"
RECEIVED_RE = re.compile(r"^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$")
EXPORT_FIELDS = {"export", "batch_id", "user_id", "install_id", "received_at", "state", "consent_commercial",
                 "client_platform", "schema"}


def export_line_problems(line):
    """Problems of one export line; [] when it can be aggregated or audited."""
    if not isinstance(line, dict):
        return ["an export line is a JSON object"]
    problems = []
    unknown = set(line) - REPORT_FIELDS - EXPORT_FIELDS
    if unknown:
        problems.append("unknown fields: " + ", ".join(sorted(unknown)))
    if line.get("export") != EXPORT:
        problems.append("export is not " + EXPORT)
    if line.get("schema") != SCHEMA:
        problems.append("schema is not " + SCHEMA)
    for field in ("batch_id", "install_id"):
        if not (isinstance(line.get(field), str) and UUID_RE.match(line[field])):
            problems.append("bad " + field)
    if not (isinstance(line.get("user_id"), str) and USER_RE.match(line["user_id"])):
        problems.append("missing or bad user_id")
    if not (isinstance(line.get("received_at"), str) and RECEIVED_RE.match(line["received_at"])):
        problems.append("bad received_at")
    if line.get("state") not in ("accepted", "quarantine"):
        problems.append("bad state")
    if not isinstance(line.get("consent_commercial"), bool):
        problems.append("bad consent_commercial")
    if "client_platform" in line and line["client_platform"] not in ("windows", "linux", "macos", "android"):
        problems.append("bad client_platform")
    # The server stores device only after box 3, so its presence is consent enough here.
    report = {k: v for k, v in line.items() if k in REPORT_FIELDS}
    problems.extend(report_problems(report, consent_device=True))
    return problems


def report_of(line):
    """The report fields of an export line, as a sampler sent them."""
    return {k: v for k, v in line.items() if k in REPORT_FIELDS}


def read_export(path):
    """The lines of an export file (JSON Lines, plain or gzip). Raises BatchError when unreadable."""
    try:
        with open(path, "rb") as handle:
            data = handle.read()
        if data[:2] == b"\x1f\x8b":
            data = gzip.decompress(data)
        text = data.decode("utf-8")
        return [json.loads(line) for line in text.splitlines() if line.strip()]
    except (OSError, EOFError, UnicodeDecodeError, ValueError) as error:
        raise BatchError("%s: not a readable export (%s)" % (path, error)) from error


def normalize_export_line(raw):
    """An export line as the ingest side serves it, brought to l3-export-v1.json.

    Accepts the stored row form too: null for an absent field, device as a device_json string,
    received_at with milliseconds, no export marker. A line without consent_commercial is taken as
    not consenting, so it can never enter the commercial data line by accident. Returns
    (line, consent_missing).
    """
    if not isinstance(raw, dict):
        return raw, False
    line = {k: v for k, v in raw.items() if v is not None}
    device = line.pop("device_json", None)
    if isinstance(device, str) and device.strip():
        try:
            parsed = json.loads(device)
        except ValueError:
            parsed = None
        if isinstance(parsed, dict) and parsed:
            line["device"] = parsed
    received = line.get("received_at")
    if isinstance(received, str) and not RECEIVED_RE.match(received):
        try:
            moment = datetime.datetime.fromisoformat(received.replace("Z", "+00:00"))
            if moment.tzinfo is None:
                moment = moment.replace(tzinfo=datetime.timezone.utc)
            line["received_at"] = moment.astimezone(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
        except ValueError:
            pass
    line.setdefault("export", EXPORT)
    line.setdefault("core_hash", "")
    missing = "consent_commercial" not in line
    if missing:
        line["consent_commercial"] = False
    return line, missing
