#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Tests for the index builders: build_dependency_index.py. Standard library only."""
import os
import subprocess
import sys
import tempfile
import unittest

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools")

LISTXML = """<?xml version="1.0"?>
<mame>
  <machine name="neogeo" isbios="yes" sourcefile="snk/neogeo.cpp"><rom name="sp-s2.sp1" size="131072" crc="9036d879"/></machine>
  <machine name="mslug" romof="neogeo" sourcefile="snk/neogeo.cpp"><rom name="201-p1.p1" size="2097152" crc="08d8daa5"/></machine>
  <machine name="mslugb" cloneof="mslug" romof="mslug" sourcefile="snk/neogeo.cpp"><rom name="b.p1" size="16" crc="00000001"/></machine>
  <machine name="namcoc76" isdevice="yes" sourcefile="namco/namcoc7x.cpp"><rom name="c76.bin" size="16384" crc="902aaa80"/></machine>
  <machine name="primglex" sourcefile="namco/namcos11.cpp"><rom name="p.bin" size="16" crc="00000002"/><device_ref name="namcoc76"/></machine>
  <machine name="ym2413" isdevice="yes" sourcefile="devices/sound/ym2413.cpp"><rom name="ym2413.bin" size="128" crc="00000003"/></machine>
  <machine name="optdev" isdevice="yes" sourcefile="devices/x.cpp"><rom name="o.bin" size="1" crc="00000004" optional="yes"/></machine>
  <machine name="puckman" sourcefile="pacman/pacman.cpp"><rom name="pm.6e" size="4096" crc="00000005"/><device_ref name="ym2413"/></machine>
  <machine name="pacman" cloneof="puckman" romof="puckman" sourcefile="pacman/pacman.cpp"><rom name="pac.6e" size="4096" crc="00000006"/><device_ref name="ym2413"/><device_ref name="optdev"/></machine>
  <machine name="gticlub" sourcefile="konami/gticlub.cpp"><rom name="g.bin" size="16" crc="00000007"/></machine>
</mame>
"""


class DependencyIndexTest(unittest.TestCase):
    def build(self, devices=None):
        with tempfile.TemporaryDirectory() as folder:
            dat = os.path.join(folder, "mame.xml")
            out = os.path.join(folder, "deps.tsv")
            with open(dat, "w", encoding="utf-8") as handle:
                handle.write(LISTXML)
            args = [sys.executable, os.path.join(TOOLS, "build_dependency_index.py"), out, dat]
            if devices is not None:
                whitelist = os.path.join(folder, "devices.txt")
                with open(whitelist, "w", encoding="utf-8") as handle:
                    handle.write("\n".join(devices) + "\n")
                args += ["--devices", whitelist]
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            table = {}
            with open(out, encoding="utf-8") as handle:
                for line in handle:
                    if line.strip():
                        romset, dep, kind = line.rstrip("\n").split("\t")
                        table.setdefault(romset, []).append((dep, kind))
            return table

    def test_the_cases_from_the_field(self):
        table = self.build()
        self.assertEqual(table.get("primglex"), [("namcoc76", "device")])
        self.assertEqual(table.get("mslug"), [("neogeo", "bios")])
        self.assertEqual(table.get("mslugb"), [("mslug", "parent"), ("neogeo", "bios")])
        self.assertNotIn("gticlub", table)

    def test_no_noise_from_devices_outside_the_list(self):
        table = self.build()
        self.assertEqual(table.get("pacman"), [("puckman", "parent")])  # never ym2413
        self.assertNotIn("puckman", table)

    def test_a_listed_device_still_needs_real_roms(self):
        table = self.build(devices=["ym2413", "optdev"])
        self.assertEqual(table.get("pacman"), [("puckman", "parent"), ("ym2413", "device")])  # optdev: optional rom only

    def test_bioses_and_devices_get_no_line(self):
        table = self.build()
        for name in ("neogeo", "namcoc76", "ym2413"):
            self.assertNotIn(name, table)


if __name__ == "__main__":
    unittest.main()
