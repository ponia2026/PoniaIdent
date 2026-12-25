#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""The command line tool, called the way a desktop app calls it, with paths outside ASCII.

usage: cli_unicode_check.py <path to the poniaident executable>

Arguments go in as Unicode, output is read as UTF-8 bytes. Every path printed must come back
byte for byte; on Windows this holds only when the executable carries its UTF-8 manifest.
Standard library only.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
import zlib

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what, file=sys.stderr)


def run(binary, *args):
    result = subprocess.run([binary] + list(args), capture_output=True)
    stdout = result.stdout.decode("utf-8")  # must be valid UTF-8, never the system code page
    return result.returncode, stdout, result.stderr.decode("utf-8", "replace")


def main(argv):
    binary = argv[1]
    base = tempfile.mkdtemp(prefix="poniaident_統一碼_")
    try:
        folder = os.path.join(base, "街機", "格鬥 遊戲")
        os.makedirs(folder)
        roms = {"a.bin": b"street-fighter-rom-a", "b.bin": b"street-fighter-rom-b"}
        for name in ("sfa.zip", "快打旋風.zip"):
            with zipfile.ZipFile(os.path.join(folder, name), "w", zipfile.ZIP_STORED) as archive:
                for rom, data in roms.items():
                    archive.writestr(rom, data)
        dat = os.path.join(base, "答案.xml")
        with open(dat, "w", encoding="utf-8") as handle:
            handle.write('<?xml version="1.0"?>\n<mame>\n  <machine name="sfa" sourcefile="capcom/cps2.cpp">\n')
            for rom, data in roms.items():
                handle.write('    <rom name="%s" size="%d" crc="%08x"/>\n' % (rom, len(data), zlib.crc32(data) & 0xFFFFFFFF))
            handle.write("  </machine>\n</mame>\n")
        index = os.path.join(base, "索引.tsv")
        with open(index, "w", encoding="utf-8") as handle:
            handle.write("sfa\tcapcom/cps2.cpp\n")

        code, out, err = run(binary, "identify", os.path.join(folder, "快打旋風.zip"), "--dat", dat, "--json")
        check(code == 0, "identify exits 0 (%s)" % err.strip())
        if code == 0:
            archive = json.loads(out)["archives"][0]
            check(archive["path"] == os.path.join(folder, "快打旋風.zip"), "identify returns the path unchanged")
            check(archive["candidates"] and archive["candidates"][0]["set"] == "sfa", "the renamed copy is sfa")

        code, out, err = run(binary, "scan", folder, "--dat", dat, "--json")
        check(code == 0, "scan exits 0 (%s)" % err.strip())
        if code == 0:
            names = sorted(os.path.basename(a["path"]) for a in json.loads(out)["archives"])
            check(names == sorted(["sfa.zip", "快打旋風.zip"]), "scan lists both archives by their own names")

        code, out, err = run(binary, "scan", base, "--dat", dat, "-r", "--ndjson")
        check(code == 0, "a recursive line by line scan exits 0 (%s)" % err.strip())
        if code == 0:
            lines = [json.loads(line) for line in out.splitlines() if line.strip()]
            folders = [l["path"] for l in lines if l.get("type") == "folder"]
            check(any(p.endswith("格鬥 遊戲") for p in folders), "folder lines carry the Chinese folder name")

        code, out, err = run(binary, "identify", os.path.join(folder, "sfa.zip"), "--dat", dat,
                             "--target", "windows-x64", "--json")
        check(code == 0, "--target windows-x64 is accepted (%s)" % err.strip())

        # A plain folder of roms declares nothing: a normal answer, not an error.
        code, out, err = run(binary, "declare", folder, "--json")
        check(code == 0, "declare on a plain folder exits 0 (%s)" % err.strip())
        if code == 0:
            answer = json.loads(out)
            check(answer["layout"] == "bare" and answer["declarations"] == [] and answer["declares"] is False,
                  "a plain folder is layout bare with no declaration")
        code, out, err = run(binary, "declare", os.path.join(base, "不存在"), "--json")
        check(code != 0, "declare on a path that is no folder still fails")

        code, out, err = run(binary, "platform", folder, "--index", index, "--json")
        check(code == 0, "platform exits 0 (%s)" % err.strip())
        if code == 0:
            buckets = {a["romset"]: a["bucket"] for a in json.loads(out)["archives"]}
            check(buckets.get("sfa") == "cps2", "platform finds the set through Chinese folders")
            check("快打旋風" in buckets, "platform reports the Chinese file name as UTF-8")
    finally:
        shutil.rmtree(base, ignore_errors=True)

    if failures:
        return 1
    print("cli_unicode_check: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
