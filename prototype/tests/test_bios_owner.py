#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Missing roms of a bios the dat names but does not describe, and a bios zip in the folder next door.

The dat (like FBNeo's arcade dat) lists a game with romof="biosx" and the bios files merged into the
game, without a biosx set of its own. The roms of biosx must be reported as the bios', not the game's,
a biosx.zip in a folder next to the game must be used, and what it lacks is named per core.
"""
import json
import os
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib

EXE = sys.argv.pop(1) if len(sys.argv) > 1 else None


def crc(data):
    return "%08x" % (zlib.crc32(data) & 0xFFFFFFFF)


GAME = {"game1.p1": b"game program one" * 64, "game1.c1": b"game graphics one" * 64}
BIOS = {"bios-a.sp1": b"bios revision a" * 64, "bios-b.sp1": b"bios revision b" * 64, "sfix.sfx": b"fix layer" * 64}


def rom_line(name, data, merge=False):
    return '<rom name="%s"%s size="%d" crc="%s"/>' % (name, ' merge="%s"' % name if merge else "", len(data), crc(data))


def write_zip(path, files):
    with zipfile.ZipFile(path, "w") as z:
        for name, data in files.items():
            z.writestr(name, data)


class BiosOwner(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = self.tmp.name
        self.dat = os.path.join(root, "test.dat")
        lines = ['<?xml version="1.0"?>', "<datafile>",
                 '<game name="game1" romof="biosx"><description>Game One</description>']
        lines += [rom_line(n, d) for n, d in GAME.items()]
        lines += [rom_line(n, d, merge=True) for n, d in BIOS.items()]
        lines += ["</game>", "</datafile>"]
        with open(self.dat, "w", encoding="utf-8") as out:
            out.write("\n".join(lines))
        self.games = os.path.join(root, "roms", "games")
        self.bios = os.path.join(root, "roms", "bios")
        os.makedirs(self.games)
        os.makedirs(self.bios)
        write_zip(os.path.join(self.games, "game1.zip"), GAME)

    def tearDown(self):
        self.tmp.cleanup()

    def identify(self):
        out = subprocess.run([EXE, "identify", os.path.join(self.games, "game1.zip"), "--dat", self.dat, "--json"],
                             capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr)
        return json.loads(out.stdout)["archives"][0]

    def test_bios_roms_belong_to_the_bios(self):
        best = self.identify()["candidates"][0]
        owners = {m["name"]: (m["owner"], m["own"], m["bios"]) for m in best["missing_by"]}
        for name in BIOS:
            self.assertEqual(owners.get(name), ("biosx", False, True), name)

    def test_an_answer_pack_keeps_the_merge_marks(self):
        pack = os.path.join(self.tmp.name, "test.pidb")
        built = subprocess.run([EXE, "pack", pack, "--dat", self.dat], capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stderr)
        out = subprocess.run([EXE, "identify", os.path.join(self.games, "game1.zip"), "--pack", pack, "--json"],
                             capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr)
        best = json.loads(out.stdout)["archives"][0]["candidates"][0]
        owners = {m["name"]: (m["owner"], m["own"], m["bios"]) for m in best["missing_by"]}
        self.assertEqual(owners.get("sfix.sfx"), ("biosx", False, True), "the pack carries the merge mark")

    def test_a_bios_zip_in_the_same_folder_is_used(self):
        write_zip(os.path.join(self.games, "biosx.zip"), {"bios-a.sp1": BIOS["bios-a.sp1"], "sfix.sfx": BIOS["sfix.sfx"]})
        best = self.identify()["candidates"][0]
        self.assertEqual(best["missing"], [], "one bios revision is enough: nothing is missing")
        self.assertEqual(best["completeness"], 1.0)
        self.assertIn("biosx.zip", best["inherited_from"])

    def test_l2_does_not_depend_on_other_folders(self):
        before = self.identify()
        write_zip(os.path.join(self.bios, "biosx.zip"), BIOS)
        after = self.identify()
        self.assertEqual(before["l3_key"], after["l3_key"], "what the archive is does not change with other folders")
        self.assertEqual(before["candidates"][0]["missing"], after["candidates"][0]["missing"])

    def test_incomplete_for_names_what_the_bios_zip_lacks(self):
        write_zip(os.path.join(self.bios, "biosx.zip"), {"bios-a.sp1": BIOS["bios-a.sp1"], "sfix.sfx": BIOS["sfix.sfx"]})
        index = os.path.join(self.tmp.name, "index.tsv")
        deps = os.path.join(self.tmp.name, "romset_dependencies.tsv")
        with open(index, "w", encoding="utf-8") as out:
            out.write("game1\ttest/game1.cpp\nbiosx\ttest/game1.cpp\n")
        with open(deps, "w", encoding="utf-8") as out:
            out.write("game1\tbiosx\tbios\n")
        out = subprocess.run([EXE, "identify", os.path.join(self.games, "game1.zip"), "--dat", self.dat,
                              "--index", index, "--json"], capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr)
        dep = json.loads(out.stdout)["archives"][0]["dependencies"][0]
        self.assertTrue(dep["found"])
        self.assertTrue(dep["found_at"].endswith("biosx.zip"))
        self.assertEqual(list(dep["incomplete_for"].values()), [["bios-b.sp1"]],
                         "the revision the zip lacks is named for the dat's core")


if __name__ == "__main__":
    if not EXE:
        print("usage: test_bios_owner.py <poniaident>")
        sys.exit(2)
    unittest.main()
