#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Tests for the L3 tools: the contract, the reference sampler and the aggregator.

Run: python3 prototype/tests/test_l3_tools.py (also registered with ctest). Standard library only.
"""
import gzip
import json
import os
import subprocess
import sys
import tempfile
import unittest
import uuid

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools")
sys.path.insert(0, TOOLS)
import l3_aggregate  # noqa: E402
import l3_contract  # noqa: E402

SET_ALGO = l3_contract.SET_HASH_ALGO
CLIENT = os.path.join(TOOLS, "l3_client_reference.py")

FIXTURE = {
    "schema": "poniaident.l3/1",
    "batch_id": "0f3c1a2e-8a4b-4c21-9c77-3d1ff50a9b11",
    "user_id": "u_7F3KQM4T9XB2ND6RVH8J5CPW0Z",
    "install_id": "5b0f2b7e-2c33-4c0a-8f4e-1a7c9d6b2e10",
    "client": {"app": "PoniaMDM/0.9.1", "platform": "windows", "locale": "zh-TW"},
    "consent": {"upload": True, "device": True, "commercial": True},
    "reports": [
        {"report_id": "8a1f0c62-3d5e-4b7a-9e21-6c0d4b8f1a33", "observed_at": "2026-12-25T21:04:11+08:00",
         "romset": "sf2ce", "crc_set_hash": "3f9a1c8e2b7d4a60", "hash_algo": SET_ALGO, "core": "fbneo",
         "core_hash": "b71e0c44a9d2f358", "core_build": "1.0.0.03", "result": "ok", "first_frame_ms": 812,
         "frames": 3600, "archive_kind": "zip", "romset_bytes": 4218880,
         "device": {"cpu": "i7-12700", "gpu": "RTX3060", "os": "Win11 23H2", "ram_gb": 32}, "app": "PoniaMDM/0.9.1"},
        {"report_id": "c4b2e7d1-9a03-4f66-8b57-2d1e6a90c7f2", "observed_at": "2026-12-25T21:04:39+08:00",
         "romset": "kof98", "crc_set_hash": "91d5be0c7a2f4418", "hash_algo": SET_ALGO, "core": "fbneo",
         "core_hash": "", "result": "fail", "fail_stage": "load", "archive_kind": "zip",
         "romset_bytes": 39845888, "app": "PoniaMDM/0.9.1"},
    ],
}

CROCKFORD = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"


def user(n):
    return "u_" + "".join(CROCKFORD[(n >> (5 * i)) & 31] for i in range(26))


def report(result="ok", romset="sf2ce", crc="1111222233334444", core="fbneo", core_hash="aaaaaaaaaaaaaaaa",
           when="2026-12-25T12:00:00+08:00"):
    return {"report_id": str(uuid.uuid4()), "observed_at": when, "romset": romset, "crc_set_hash": crc,
            "hash_algo": SET_ALGO, "core": core, "core_hash": core_hash, "result": result, "app": "Test/1"}


def batch(user_id, install_id, reports, commercial=True):
    return {"schema": "poniaident.l3/1", "batch_id": str(uuid.uuid4()), "user_id": user_id,
            "install_id": install_id, "client": {"app": "Test/1", "platform": "linux"},
            "consent": {"upload": True, "device": False, "commercial": commercial}, "reports": reports}


def run_aggregate(batches, **options):
    named = [("b%d" % i, b) for i, b in enumerate(batches)]
    return l3_aggregate.aggregate(named, **options)


def one_person_per_machine(results_by_person, **report_args):
    """[result per person] -> batches, each person on their own machine."""
    return [batch(user(i + 1), str(uuid.uuid4()), [report(result, **report_args)])
            for i, result in enumerate(results_by_person)]


class ContractTest(unittest.TestCase):
    def test_fixture_is_valid(self):
        self.assertEqual(l3_contract.batch_problems(FIXTURE), [])

    def test_whitelist_and_identity(self):
        no_user = dict(FIXTURE)
        del no_user["user_id"]
        self.assertTrue(l3_contract.batch_problems(no_user))
        with_path = json.loads(json.dumps(FIXTURE))
        with_path["reports"][0]["path"] = "C:/roms/sf2ce.zip"
        self.assertTrue(any("unknown fields: path" in p for p in l3_contract.batch_problems(with_path)))
        upload_off = json.loads(json.dumps(FIXTURE))
        upload_off["consent"]["upload"] = False
        self.assertTrue(l3_contract.batch_problems(upload_off))
        device_off = json.loads(json.dumps(FIXTURE))
        device_off["consent"]["device"] = False
        self.assertTrue(any("device sent without" in p for p in l3_contract.batch_problems(device_off)))

    def test_unreadable_batch_is_an_error_not_a_crash(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "bad.json")
            with open(path, "w") as handle:
                handle.write("{not json")
            with self.assertRaises(l3_contract.BatchError):
                l3_contract.read_batch(path)


class AggregateTest(unittest.TestCase):
    def test_one_vote_per_person(self):
        # A on five machines all ok, B fail, C ok, D partial: per person (1+0+1+0)/4 = 0.5.
        batches = [batch(user(1), str(uuid.uuid4()), [report("ok")]) for _ in range(5)]
        batches += one_person_per_machine(["fail", "ok", "partial"])
        batches[5]["user_id"], batches[6]["user_id"], batches[7]["user_id"] = user(2), user(3), user(4)
        rows, _, manifest = run_aggregate(batches)
        self.assertEqual(len(rows), 1)
        row = dict(zip(l3_aggregate.COLUMNS, rows[0]))
        self.assertEqual((row["users"], row["installs"], row["ok_ratio"], row["verdict"]), ("4", "8", "0.5000", "medium"))
        self.assertEqual(manifest["users"], 4)

    def test_builds_are_merged_not_split(self):
        # Two builds of one core, two people each: four people together pass the threshold.
        batches = one_person_per_machine(["ok", "ok"], core_hash="aaaaaaaaaaaaaaaa")
        batches += [batch(user(10 + i), str(uuid.uuid4()), [report("ok", core_hash="bbbbbbbbbbbbbbbb")]) for i in range(2)]
        rows, _, manifest = run_aggregate(batches)
        self.assertEqual(manifest["keys_published"], 1)
        row = dict(zip(l3_aggregate.COLUMNS, rows[0]))
        self.assertEqual((row["users"], row["builds"], row["trusted"], row["verdict"]), ("4", "2", "1", "high"))

    def test_romset_stays_in_the_key(self):
        # Same roms, different set names: different machines, so different rows.
        batches = one_person_per_machine(["ok"] * 3, romset="32x") + one_person_per_machine(["fail"] * 3, romset="32xj")
        for i, b in enumerate(batches):
            b["user_id"] = user(20 + i)
        rows, _, _ = run_aggregate(batches)
        self.assertEqual(sorted((r[0], r[4]) for r in rows), [("32x", "high"), ("32xj", "fails")])

    def test_untrusted_is_never_high(self):
        rows, _, manifest = run_aggregate(one_person_per_machine(["ok"] * 3, core_hash=""))
        row = dict(zip(l3_aggregate.COLUMNS, rows[0]))
        self.assertEqual((row["verdict"], row["builds"], row["trusted"]), ("medium", "0", "0"))
        self.assertEqual(manifest["keys_untrusted"], 1)

    def test_threshold(self):
        rows, _, manifest = run_aggregate(one_person_per_machine(["ok"] * 2))
        self.assertEqual((rows, manifest["keys_held_back"]), ([], 1))
        # Three people but only two machines between them: still held back.
        batches = one_person_per_machine(["ok"] * 3)
        batches[2]["install_id"] = batches[1]["install_id"]
        rows, _, _ = run_aggregate(batches)
        self.assertEqual(rows, [])

    def test_honest_player_is_not_quarantined(self):
        # 20 games, all ok, over 20 days: what an honest player sends.
        spread = [report("ok", romset="g%d" % d, when="2026-12-%02dT20:00:00+08:00" % (d + 1)) for d in range(20)]
        batches = [batch(user(30), str(uuid.uuid4()), spread)]
        batches += [batch(user(31 + i), str(uuid.uuid4()), [report("ok", romset="g0")]) for i in range(2)]
        rows, _, manifest = run_aggregate(batches)
        self.assertEqual(manifest["installs_quarantined"], 0)
        self.assertIn("g0", [r[0] for r in rows])

    def test_burst_is_quarantined(self):
        burst = [report("ok", romset="g%d" % i, when="2026-12-25T20:00:%02d+08:00" % i) for i in range(20)]
        same_second = [report(r, romset="h%d" % i, when="2026-12-25T21:00:00+08:00")
                       for i, r in enumerate(["ok", "fail"] * 10)]
        mixed_fast = [report(r, romset="k%d" % i, when="2026-12-25T22:00:%02d+08:00" % i)
                      for i, r in enumerate(["ok", "fail"] * 10)]
        _, _, manifest = run_aggregate([batch(user(40), str(uuid.uuid4()), burst),
                                        batch(user(41), str(uuid.uuid4()), same_second),
                                        batch(user(42), str(uuid.uuid4()), mixed_fast)])
        # all ok within a minute and all in one second are machine made; mixed results over 20 s are not
        self.assertEqual(manifest["installs_quarantined"], 2)

    def test_resent_reports_count_once(self):
        batches = one_person_per_machine(["ok"] * 3)
        rows, _, manifest = run_aggregate(batches + [json.loads(json.dumps(batches[0]))])
        self.assertEqual(manifest["reports"], 3)

    def test_rollup_keeps_old_votes_at_medium(self):
        # Two content versions of one set, two people each: no exact row, one rollup row.
        batches = one_person_per_machine(["ok", "ok"], crc="1111111111111111")
        batches += [batch(user(50 + i), str(uuid.uuid4()), [report("ok", crc="2222222222222222")]) for i in range(2)]
        rows, rollup, manifest = run_aggregate(batches)
        self.assertEqual(rows, [])
        self.assertEqual(len(rollup), 1)
        row = dict(zip(l3_aggregate.ROLLUP_COLUMNS, rollup[0]))
        self.assertEqual((row["users"], row["contents"], row["verdict"]), ("4", "2", "medium"))
        self.assertEqual(manifest["rollup_published"], 1)

    def test_commercial_only(self):
        batches = one_person_per_machine(["ok"] * 3)
        batches[0]["consent"]["commercial"] = False
        rows, _, _ = run_aggregate(batches, commercial_only=True)
        self.assertEqual(rows, [])


class ClientTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.dir = self.folder.name
        self.identity = os.path.join(self.dir, "identity.json")
        self.state = os.path.join(self.dir, "state")
        self.key_file = os.path.join(self.dir, "key.json")
        with open(self.key_file, "w") as handle:
            json.dump({"l3_key": {"romset": "sf2ce", "hash_algo": SET_ALGO, "hash": "1111222233334444"}}, handle)
        self.assertEqual(self.client("init").returncode, 0)

    def tearDown(self):
        self.folder.cleanup()

    def client(self, *args):
        return subprocess.run([sys.executable, CLIENT, "--state", self.state, "--identity", self.identity] + list(args),
                              capture_output=True, text=True)

    def queue(self, count):
        lines = []
        for i in range(count):
            r = report("ok")
            r["observed_at"] = "2026-12-25T12:%02d:%02d+08:00" % (i // 60 % 60, i % 60)
            lines.append(json.dumps(r))
        with open(os.path.join(self.state, "queue.jsonl"), "w") as handle:
            handle.write("\n".join(lines) + "\n")

    def exported_count(self):
        path = os.path.join(self.state, "exported.jsonl")
        if not os.path.exists(path):
            return 0
        with open(path) as handle:
            return sum(1 for line in handle if line.strip())

    def reports_in(self, path):
        with gzip.open(path) as handle:
            return json.load(handle)["reports"]

    def test_split_export_writes_every_report(self):
        self.queue(501)
        out = os.path.join(self.dir, "batch.json.gz")
        result = self.client("export", "--out", out, "--platform", "linux")
        self.assertEqual(result.returncode, 0, result.stderr)
        parts = [os.path.join(self.dir, "batch-%d.json.gz" % n) for n in (1, 2)]
        self.assertEqual([len(self.reports_in(p)) for p in parts], [500, 1])
        self.assertEqual(self.exported_count(), 501)

    def test_bad_name_exports_nothing(self):
        self.queue(501)
        result = self.client("export", "--out", os.path.join(self.dir, "batch.gz"), "--platform", "linux")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(".json.gz", result.stderr)
        self.assertEqual(self.exported_count(), 0)
        self.assertEqual([n for n in os.listdir(self.dir) if n.startswith("batch")], [])

    def test_existing_batch_is_not_overwritten(self):
        self.queue(3)
        out = os.path.join(self.dir, "batch.json.gz")
        with open(out, "wb") as handle:
            handle.write(b"an earlier batch")
        self.assertNotEqual(self.client("export", "--out", out, "--platform", "linux").returncode, 0)
        self.assertEqual(self.exported_count(), 0)
        self.assertEqual(self.client("export", "--out", out, "--platform", "linux", "--force").returncode, 0)
        self.assertEqual(self.exported_count(), 3)

    def test_device_leaves_only_with_consent(self):
        args = ["record", "--identify-json", self.key_file, "--core", "fbneo", "--result", "ok",
                "--device-cpu", "i7", "--device-ram-gb", "16"]
        self.assertEqual(self.client(*args).returncode, 0)
        off = os.path.join(self.dir, "off.json.gz")
        self.assertEqual(self.client("export", "--out", off, "--platform", "linux").returncode, 0)
        self.assertNotIn("device", self.reports_in(off)[0])
        self.assertEqual(self.client(*args).returncode, 0)
        on = os.path.join(self.dir, "on.json.gz")
        self.assertEqual(self.client("export", "--out", on, "--platform", "linux", "--consent-device").returncode, 0)
        self.assertEqual(self.reports_in(on)[0]["device"], {"cpu": "i7", "ram_gb": 16})

    def test_commercial_consent_is_fixed_at_upload(self):
        record = ["record", "--identify-json", self.key_file, "--core", "fbneo", "--result", "ok"]
        self.assertEqual(self.client(*record).returncode, 0)
        self.assertEqual(self.client(*record).returncode, 0)
        on = os.path.join(self.dir, "on.json.gz")
        self.assertEqual(self.client("export", "--out", on, "--platform", "linux", "--consent-commercial").returncode, 0)
        self.assertEqual(self.client(*record).returncode, 0)  # recorded after box 2 was turned off
        off = os.path.join(self.dir, "off.json.gz")
        self.assertEqual(self.client("export", "--out", off, "--platform", "linux").returncode, 0)

        first = l3_contract.read_batch(on)
        later = l3_contract.read_batch(off)
        self.assertEqual((first["consent"]["commercial"], len(first["reports"])), (True, 2))
        self.assertEqual((later["consent"]["commercial"], len(later["reports"])), (False, 1))
        # The first upload keeps its permission: turning box 2 off later only affects later uploads.
        _, _, manifest = l3_aggregate.aggregate([("on", first), ("off", later)], min_users=1, min_installs=1,
                                                commercial_only=True)
        self.assertEqual(manifest["reports"], 2)

    def test_one_run_is_one_archive(self):
        scan = os.path.join(self.dir, "scan.json")
        archive = {"l3_key": {"romset": "sf2ce", "hash_algo": SET_ALGO, "hash": "1111222233334444"}}
        with open(scan, "w") as handle:
            json.dump({"archives": [dict(archive, path="/r/sf2ce.zip"), dict(archive, path="/r/kof98.zip")]}, handle)
        base = ["record", "--identify-json", scan, "--core", "fbneo", "--result", "ok"]
        self.assertNotEqual(self.client(*base).returncode, 0)
        self.assertEqual(self.client(*(base + ["--archive", "sf2ce.zip"])).returncode, 0)

    def test_reset_identity_keeps_the_old_one_for_withdrawal(self):
        with open(self.identity) as handle:
            before = json.load(handle)
        self.assertEqual(self.client("init", "--reset-identity").returncode, 0)
        with open(self.identity) as handle:
            after = json.load(handle)
        self.assertNotEqual(after["user_id"], before["user_id"])
        self.assertEqual(after["previous"][0]["user_token"], before["user_token"])

    def test_missing_install_is_a_message(self):
        os.remove(os.path.join(self.state, "install.json"))
        self.queue(1)
        result = self.client("export", "--out", os.path.join(self.dir, "x.json.gz"), "--platform", "linux")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("run init first", result.stderr)
        self.assertNotIn("Traceback", result.stderr)


def export_line(user_id, install_id, result="ok", state="accepted", commercial=True, **report_args):
    line = report(result, **report_args)
    line.update({"export": "poniaident.l3-export/1", "batch_id": str(uuid.uuid4()), "user_id": user_id,
                 "install_id": install_id, "received_at": "2026-12-24T10:00:00Z", "state": state,
                 "consent_commercial": commercial, "client_platform": "windows", "schema": "poniaident.l3/1"})
    return line


class ExportAggregateTest(unittest.TestCase):
    def test_export_lines_aggregate_like_batches(self):
        lines = [export_line(user(60 + i), str(uuid.uuid4())) for i in range(3)]
        rows, _, manifest = l3_aggregate.aggregate([("raw-2026-12-24.jsonl.gz", lines)])
        self.assertEqual(len(rows), 1)
        self.assertEqual(dict(zip(l3_aggregate.COLUMNS, rows[0]))["users"], "3")
        self.assertEqual(manifest["received_window"], {"first": "2026-12-24", "last": "2026-12-24"})
        self.assertEqual(l3_contract.export_line_problems(lines[0]), [])

    def test_bad_line_is_dropped_alone(self):
        lines = [export_line(user(70 + i), str(uuid.uuid4())) for i in range(3)]
        broken = export_line(user(73), str(uuid.uuid4()))
        broken["path"] = "C:/roms/sf2ce.zip"
        rows, _, manifest = l3_aggregate.aggregate([("raw.jsonl", lines + [broken])])
        self.assertEqual((len(rows), manifest["export_lines"], manifest["export_lines_invalid"]), (1, 4, 1))

    def test_server_quarantine_and_commercial_line(self):
        lines = [export_line(user(80 + i), str(uuid.uuid4()), commercial=(i != 0)) for i in range(3)]
        lines.append(export_line(user(83), str(uuid.uuid4()), result="fail", state="quarantine"))
        rows, _, manifest = l3_aggregate.aggregate([("raw.jsonl", lines)])
        self.assertEqual(manifest["export_lines_quarantined_by_server"], 1)
        self.assertEqual(dict(zip(l3_aggregate.COLUMNS, rows[0]))["ok_ratio"], "1.0000")
        rows, _, _ = l3_aggregate.aggregate([("raw.jsonl", lines)], commercial_only=True)
        self.assertEqual(rows, [])  # only two people allowed commercial use

    def test_same_report_in_a_batch_and_an_export_counts_once(self):
        batches = one_person_per_machine(["ok"] * 3)
        copied = batches[0]["reports"][0]
        line = export_line(batches[0]["user_id"], batches[0]["install_id"])
        line.update(copied)
        named = [("b%d" % i, b) for i, b in enumerate(batches)] + [("raw.jsonl", [line])]
        _, _, manifest = l3_aggregate.aggregate(named)
        self.assertEqual(manifest["reports"], 3)

    def test_unreadable_export(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "raw-x.jsonl.gz")
            with open(path, "wb") as handle:
                handle.write(b"\x1f\x8bnot gzip")
            with self.assertRaises(l3_contract.BatchError):
                l3_contract.read_export(path)


class PullTest(unittest.TestCase):
    """l3_pull.py against a stand-in for the export endpoint."""

    TOKEN = "test-export-token"

    def setUp(self):
        import http.server
        import threading

        lines = [export_line(user(90 + i), str(uuid.uuid4())) for i in range(3)]
        body = gzip.compress(("\n".join(json.dumps(l) for l in lines) + "\n").encode("utf-8"))
        token = self.TOKEN
        self.requests = requests = []
        revoked_list = getattr(self, "REVOKED", None)

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                requests.append(self.path)
                if self.headers.get("Authorization") != "Bearer " + token:
                    self.send_response(401)
                    self.end_headers()
                    return
                if self.path == "/v1/revoked" and revoked_list is not None:
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(json.dumps(revoked_list).encode("utf-8"))
                    return
                if self.path == "/v1/export?day=2026-12-23":
                    self.send_response(200)
                    self.send_header("Content-Type", "application/x-ndjson")
                    self.send_header("Content-Encoding", "gzip")
                    self.end_headers()
                    self.wfile.write(body)
                    return
                self.send_response(404)
                self.end_headers()

            def log_message(self, *args):
                pass

        self.server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.base = "http://127.0.0.1:%d" % self.server.server_address[1]
        self.folder = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.folder.cleanup()

    def pull(self, token, *extra):
        env = dict(os.environ)
        env.pop("L3_EXPORT_TOKEN", None)
        if token is not None:
            env["L3_EXPORT_TOKEN"] = token
        return subprocess.run([sys.executable, os.path.join(TOOLS, "l3_pull.py"), "--out", self.folder.name,
                               "--base-url", self.base, "--since", "2026-12-22", "--until", "2026-12-24"]
                              + list(extra), capture_output=True, text=True, env=env)

    def test_no_withdrawal_list_is_not_an_error(self):
        revoked = os.path.join(self.folder.name, "..", "revoked-none.json")
        result = self.pull(self.TOKEN, "--revoked", revoked)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("no withdrawal list", result.stdout)
        self.assertFalse(os.path.exists(revoked))

    def test_pull_writes_days_with_data(self):
        result = self.pull(self.TOKEN)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(os.listdir(self.folder.name), ["raw-2026-12-23.jsonl.gz"])
        # No day index on this server: one try for it, then every day of the range.
        self.assertEqual(self.requests[0], "/v1/export/index")
        self.assertEqual(len(self.requests), 4)
        self.assertIn("3 line(s), 0 not valid", result.stdout)
        self.assertNotIn("u_", result.stdout + result.stderr)  # never an identifier in the log
        lines = l3_contract.read_export(os.path.join(self.folder.name, "raw-2026-12-23.jsonl.gz"))
        rows, _, _ = l3_aggregate.aggregate([("raw.jsonl.gz", lines)])
        self.assertEqual(len(rows), 1)

    def test_not_configured_and_refused(self):
        self.assertEqual(self.pull(None).returncode, 3)
        self.assertEqual(self.requests, [])
        self.assertEqual(self.pull("wrong").returncode, 2)
        self.assertEqual(os.listdir(self.folder.name), [])


def stored_row(user_id, install_id, day):
    """A report the way the ingest side stores and serves it today: D1 columns, null for absent
    fields, device_json as a string, milliseconds, no consent_commercial, no export marker."""
    r = report("ok")
    row = {c: None for c in ("core_build", "fail_stage", "first_frame_ms", "frames", "archive_kind",
                             "romset_bytes", "bios_state", "device_json")}
    row.update({k: r[k] for k in ("report_id", "observed_at", "romset", "crc_set_hash", "hash_algo", "core",
                                  "core_hash", "result", "app")})
    row.update({"batch_id": str(uuid.uuid4()), "user_id": user_id, "install_id": install_id,
                "schema": "poniaident.l3/1", "received_at": day + "T10:00:00.123Z", "client_platform": "windows",
                "state": "accepted", "device_json": json.dumps({"cpu": "i7", "ram_gb": 16})})
    return row


class PoniaWebFormatPullTest(unittest.TestCase):
    """l3_pull.py against the export as the ingest side serves it today, with its day index."""

    TOKEN = "test-export-token"

    def setUp(self):
        import http.server
        import threading

        days = {"2026-12-10": [stored_row(user(110), str(uuid.uuid4()), "2026-12-10")],
                "2026-12-23": [stored_row(user(111 + i), str(uuid.uuid4()), "2026-12-23") for i in range(3)]}
        token = self.TOKEN

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                if self.headers.get("Authorization") != "Bearer " + token:
                    self.send_response(403)
                    self.end_headers()
                    return
                if self.path == "/v1/export/index":
                    body = json.dumps({"keep_days": 90, "last_export_day": None,
                                       "days": [{"day": d, "reports": len(r)} for d, r in sorted(days.items())]})
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(body.encode("utf-8"))
                    return
                if self.path.startswith("/v1/export?day="):
                    rows = days.get(self.path.split("=", 1)[1], [])
                    text = "".join(json.dumps(r) + "\n" for r in rows)
                    self.send_response(200)  # an empty day is an empty gzip, not a 404
                    self.send_header("Content-Type", "application/gzip")
                    self.end_headers()
                    self.wfile.write(gzip.compress(text.encode("utf-8")))
                    return
                self.send_response(404)
                self.end_headers()

            def log_message(self, *args):
                pass

        self.server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.base = "http://127.0.0.1:%d" % self.server.server_address[1]
        self.folder = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.folder.cleanup()

    def pull(self, token):
        env = dict(os.environ, L3_EXPORT_TOKEN=token)
        return subprocess.run([sys.executable, os.path.join(TOOLS, "l3_pull.py"), "--out", self.folder.name,
                               "--base-url", self.base, "--since", "2026-12-22", "--until", "2026-12-24"],
                              capture_output=True, text=True, env=env)

    def test_stored_rows_are_normalized_and_the_backlog_is_pulled(self):
        result = self.pull(self.TOKEN)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(sorted(os.listdir(self.folder.name)), ["raw-2026-12-10.jsonl.gz", "raw-2026-12-23.jsonl.gz"])
        self.assertIn("1 older day(s) never pulled", result.stdout)
        self.assertIn("4 line(s), 0 not valid", result.stdout)
        self.assertIn("4 line(s) carried no consent_commercial", result.stdout)
        lines = l3_contract.read_export(os.path.join(self.folder.name, "raw-2026-12-23.jsonl.gz"))
        self.assertEqual(l3_contract.export_line_problems(lines[0]), [])
        self.assertEqual(lines[0]["device"], {"cpu": "i7", "ram_gb": 16})
        self.assertEqual(lines[0]["received_at"], "2026-12-23T10:00:00Z")
        self.assertIs(lines[0]["consent_commercial"], False)
        self.assertNotIn("core_build", lines[0])
        rows, _, _ = l3_aggregate.aggregate([("raw-2026-12-23.jsonl.gz", lines)])
        self.assertEqual(len(rows), 1)
        rows, _, _ = l3_aggregate.aggregate([("raw-2026-12-23.jsonl.gz", lines)], commercial_only=True)
        self.assertEqual(rows, [], "no consent recorded means no commercial use")

    def test_bad_token_is_refused(self):
        self.assertEqual(self.pull("wrong").returncode, 2)


class ExcludeUsersTest(unittest.TestCase):
    def test_test_identities_do_not_vote(self):
        batches = one_person_per_machine(["ok"] * 3)
        rows, _, manifest = run_aggregate(batches, exclude_users=[batches[0]["user_id"]])
        self.assertEqual((rows, manifest["excluded_users"], manifest["reports_excluded"]), ([], 1, 1))


class PullWithdrawalsTest(PullTest):
    REVOKED = {"users": [user(99)], "installs": []}

    def test_withdrawal_list_is_saved(self):
        revoked = os.path.join(self.folder.name, "revoked.json")
        result = self.pull(self.TOKEN, "--revoked", revoked)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("1 person(s), 0 machine(s)", result.stdout)
        with open(revoked) as handle:
            self.assertEqual(json.load(handle), self.REVOKED)

    def test_no_withdrawal_list_is_not_an_error(self):
        pass  # this server has one


class ArchiveTest(unittest.TestCase):
    """l3_archive.py keeps the private month files in step with what the ingest side holds."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.archive = os.path.join(self.folder.name, "archive")
        self.pulled = os.path.join(self.folder.name, "pulled")
        os.makedirs(self.archive)
        os.makedirs(self.pulled)

    def tearDown(self):
        self.folder.cleanup()

    def line(self, day, who=1, report_id=None):
        line = export_line(user(who), "5b0f2b7e-2c33-4c0a-8f4e-1a7c9d6b2e1%d" % (who % 10))
        line["received_at"] = day + "T10:00:00Z"
        if report_id:
            line["report_id"] = report_id
        return line

    def write(self, path, lines):
        with gzip.open(path, "wb") as handle:
            handle.write(("\n".join(json.dumps(l) for l in lines) + "\n").encode("utf-8"))

    def month(self, month):
        path = os.path.join(self.archive, "raw-%s.jsonl.gz" % month)
        return {l["report_id"] for l in l3_contract.read_export(path)} if os.path.exists(path) else None

    def run_archive(self, since, until, *extra, today="2026-12-25"):
        return subprocess.run([sys.executable, os.path.join(TOOLS, "l3_archive.py"), "--archive", self.archive,
                               "--pulled", self.pulled, "--since", since, "--until", until, "--today", today]
                              + list(extra), capture_output=True, text=True)

    def test_recent_days_follow_the_server_old_days_only_add(self):
        old = self.line("2026-09-26", report_id="00000000-0000-4000-8000-000000000001")   # past the 85 day window
        kept = self.line("2026-12-20", report_id="00000000-0000-4000-8000-000000000002")
        withdrawn = self.line("2026-12-20", report_id="00000000-0000-4000-8000-000000000003")
        emptied = self.line("2026-12-21", report_id="00000000-0000-4000-8000-000000000004")
        self.write(os.path.join(self.archive, "raw-2026-09.jsonl.gz"), [old])
        self.write(os.path.join(self.archive, "raw-2026-12.jsonl.gz"), [kept, withdrawn, emptied])
        fresh = self.line("2026-12-24", report_id="00000000-0000-4000-8000-000000000005")
        late = self.line("2026-09-26", report_id="00000000-0000-4000-8000-000000000006")
        self.write(os.path.join(self.pulled, "raw-2026-12-20.jsonl.gz"), [kept])   # withdrawn is gone
        self.write(os.path.join(self.pulled, "raw-2026-12-24.jsonl.gz"), [fresh])  # 12-21 has no file now
        self.write(os.path.join(self.pulled, "raw-2026-09-26.jsonl.gz"), [late])   # partly purged day
        result = self.run_archive("2026-09-26", "2026-12-24")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.month("2026-12"), {kept["report_id"], fresh["report_id"]})
        self.assertEqual(self.month("2026-09"), {old["report_id"], late["report_id"]})
        self.assertNotIn("u_", result.stdout + result.stderr)

    def test_withdrawal_and_retention(self):
        gone = self.line("2026-02-10", who=5, report_id="00000000-0000-4000-8000-000000000011")
        stays = self.line("2026-02-11", who=6, report_id="00000000-0000-4000-8000-000000000012")
        expired = self.line("2025-12-31", who=6, report_id="00000000-0000-4000-8000-000000000013")
        self.write(os.path.join(self.archive, "raw-2026-02.jsonl.gz"), [gone, stays])
        self.write(os.path.join(self.archive, "raw-2025-12.jsonl.gz"), [expired])
        revoked = os.path.join(self.folder.name, "revoked.json")
        with open(revoked, "w") as handle:
            json.dump({"users": [user(5)], "installs": []}, handle)
        result = self.run_archive("2026-10-01", "2026-12-24", "--revoked", revoked)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.month("2026-02"), {stays["report_id"]})
        self.assertIsNone(self.month("2025-12"))  # twelve months back from 2026-12 starts at 2026-01
        self.assertIn("1 withdrawn, 1 past 12 months", result.stdout)

    def test_archive_feeds_the_aggregator(self):
        lines = [self.line("2026-12-2%d" % i, who=40 + i) for i in range(3)]
        for i, line in enumerate(lines):
            line["install_id"] = str(uuid.uuid4())
            self.write(os.path.join(self.pulled, "raw-2026-12-2%d.jsonl.gz" % i), [line])
        self.assertEqual(self.run_archive("2026-12-20", "2026-12-24").returncode, 0)
        archived = l3_contract.read_export(os.path.join(self.archive, "raw-2026-12.jsonl.gz"))
        rows, _, _ = l3_aggregate.aggregate([("raw-2026-12.jsonl.gz", archived)])
        self.assertEqual(dict(zip(l3_aggregate.COLUMNS, rows[0]))["users"], "3")


if __name__ == "__main__":
    unittest.main()
