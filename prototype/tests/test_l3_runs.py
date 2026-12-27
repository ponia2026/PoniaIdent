#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""tools/l3_add_runs.py: a batch of real runs becomes lines of the L3 results file."""
import json
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "l3_add_runs.py")
SET_ALGO = "crc32-sorted-sha256-16@1"


def run_tool(*args):
    return subprocess.run([sys.executable, TOOL, *args], capture_output=True, text=True)


def read_lines(path):
    with open(path, encoding="utf-8") as handle:
        lines = [line.rstrip("\n").split("\t") for line in handle if line.strip() and not line.startswith("#")]
    header = lines[0]
    return [dict(zip(header, line)) for line in lines[1:]]


class AddRunsTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        base = self.dir.name
        self.results = os.path.join(base, "l3", "l3_results.tsv")
        self.scan = os.path.join(base, "scan.json")
        archives = [
            {"path": "/roms/MAME FTG/tekken2.zip",
             "l3_key": {"romset": "tekken2a", "hash_algo": SET_ALGO, "hash": "aaaa"}},
            {"path": "/roms/MAME ACT/batmanfr.zip",
             "l3_key": {"romset": "batmanfr", "hash_algo": SET_ALGO, "hash": "bbbb"}},
            {"path": "/roms/bios/neogeo.zip", "l3_key": {"romset": "", "hash_algo": "", "hash": ""}},
        ]
        with open(self.scan, "w", encoding="utf-8") as out:
            json.dump({"archives": archives}, out)
        self.runs = os.path.join(base, "runs.csv")
        self.write_runs([
            ("tekken2.zip", "mamearcade", "fails"),
            ("tekken2.zip", "mame2003_plus", "ok"),
            ("/roms/MAME ACT/batmanfr.zip", "mamearcade", "fails"),
            ("batmanfr.zip", "mame2003_plus", "ok"),
            ("batmanfr.zip", "mame2003_plus", "ok"),
            ("neogeo.zip", "fbneo", "ok"),
        ])

    def tearDown(self):
        self.dir.cleanup()

    def write_runs(self, rows):
        with open(self.runs, "w", encoding="utf-8", newline="") as out:
            out.write("file,core,result\n")
            for row in rows:
                out.write(",".join(row) + "\n")

    def add(self, source="batch1", target="android-v8a"):
        return run_tool(self.results, self.scan, self.runs, "--source", source, "--target", target,
                        "--date", "2026-12-25")

    def test_runs_become_lines_under_the_content_key(self):
        done = self.add()
        self.assertEqual(done.returncode, 0, done.stderr)
        lines = read_lines(self.results)
        by = {(l["romset"], l["core"]): l for l in lines}
        self.assertEqual(len(lines), 4)
        self.assertEqual(by[("tekken2a", "mame2003_plus")]["ok"], "1", "named after the identified set")
        self.assertEqual(by[("batmanfr", "mame2003_plus")]["ok"], "2", "runs of one content and core add up")
        self.assertEqual(by[("batmanfr", "mamearcade")]["fails"], "1")
        self.assertEqual(by[("batmanfr", "mamearcade")]["target"], "android-v8a")
        self.assertEqual(by[("batmanfr", "mamearcade")]["last_run"], "2026-12-25")
        self.assertIn("neogeo.zip", done.stdout, "an archive without a content key is named, not recorded")
        self.assertNotIn("users", open(self.results, encoding="utf-8").read().split("\n")[3], "no people in the file")

    def test_the_same_batch_again_replaces_it(self):
        self.add()
        self.add()
        lines = read_lines(self.results)
        self.assertEqual(len(lines), 4, "adding a batch twice does not count it twice")
        self.write_runs([("batmanfr.zip", "mame2003_plus", "ok")])
        self.add(source="batch2", target="linux-arm64")
        lines = read_lines(self.results)
        self.assertEqual(len(lines), 5, "another batch adds its own lines")
        self.assertEqual({l["source"] for l in lines}, {"batch1", "batch2"})

    def test_bad_input_is_refused(self):
        self.write_runs([("batmanfr.zip", "mamearcade", "maybe")])
        self.assertEqual(self.add().returncode, 2, "a result is ok or fails")
        self.write_runs([("batmanfr.zip", "Mame Arcade", "ok")])
        self.assertEqual(self.add().returncode, 2, "a core is a core name")
        self.assertFalse(os.path.exists(self.results), "nothing is written for a refused batch")
        self.assertEqual(run_tool(self.results, self.scan, self.runs).returncode, 2, "source and target are required")

    def test_frames_and_reason_columns(self):
        with open(self.runs, "w", encoding="utf-8", newline="") as out:
            out.write("file,core,result,frames,reason\n")
            out.write("batmanfr.zip,mamearcade,ok,20,\n")
        self.assertEqual(self.add().returncode, 2, "an ok run of fewer than 30 frames is refused")
        with open(self.runs, "w", encoding="utf-8", newline="") as out:
            out.write("file,core,result,frames,reason\n")
            out.write("batmanfr.zip,mamearcade,fails,3,missing_rom\n")
            out.write("batmanfr.zip,mame2003_plus,ok,1800,\n")
        self.assertEqual(self.add().returncode, 0, "a short failure and a long run are both fine")


if __name__ == "__main__":
    unittest.main()
