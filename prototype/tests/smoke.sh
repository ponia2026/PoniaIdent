#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
#
# End to end check of the milestone 1 + 2 engine: build fixtures, identify them, compare.
# The fixtures also cover the three rules that came out of the real rom testing: parent and
# bios inheritance, bios revision tolerance, and "a complete set that carries the archive
# name wins over a parent that merely matches more files".
set -euo pipefail

BIN="${1:?usage: smoke.sh <path to the poniaident binary>}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

python3 - "$WORK" <<'PY'
import os
import sys
import zipfile
import zlib

work = sys.argv[1]
roms = os.path.join(work, "roms")
os.makedirs(roms, exist_ok=True)

# alpha and delta are described by both dats, so they also test the tie break.
# gamma is incomplete on disk: the archive only carries one of its two roms.
games = {
    "alpha": {"a1.bin": b"alpha-one", "a2.bin": b"alpha-two"},
    "beta": {"b1.bin": b"beta-one"},
    "gamma": {"c1.bin": b"gamma-one", "c2.bin": b"gamma-two"},
    "delta": {"d1.bin": b"delta-one"},
    # zeta needs two files of its own plus the sysbios zip next to it.
    "zeta": {"z1.bin": b"zeta-one", "z2.bin": b"zeta-two"},
    # eta needs a bios zip that is not in the folder at all.
    "eta": {"e1.bin": b"eta-one"},
    # omega is a clone of alpha, and its zip is a merged pack holding alpha's files too.
    "omega": {"o1.bin": b"omega-one"},
    # theta is complete in the fbneo dat only; mame2010 wants one file more, so mame2010 is a
    # worse explanation and must not be offered as an alternative.
    "theta": {"t1.bin": b"theta-one"},
    # iota is complete in both dats, which point at two different cores: a real either/or.
    "iota": {"i1.bin": b"iota-one"},
}
bios = {
    "sysbios": {"sb1.bin": b"sysbios-one", "sb2.bin": b"sysbios-two"},
    "gonebios": {"mb1.bin": b"gonebios-one"},
}
# What the bios sets contribute to the games that romof them, exactly like the real dats.
inherited_roms = {
    "zeta": {"sb1.bin": bios["sysbios"]["sb1.bin"], "sb2.bin": bios["sysbios"]["sb2.bin"]},
    "eta": {"mb1.bin": bios["gonebios"]["mb1.bin"]},
    "omega": dict(games["alpha"]),
}

def write_zip(name, files):
    with zipfile.ZipFile(os.path.join(roms, name + ".zip"), "w", zipfile.ZIP_STORED) as arc:
        for rom_name, data in files.items():
            arc.writestr(rom_name, data)

for name, files in games.items():
    write_zip(name, files)
write_zip("gamma", {"c1.bin": games["gamma"]["c1.bin"]})   # incomplete on purpose
write_zip("stranger", {"unknown.bin": b"nobody-knows-this"})
write_zip("omega", dict(games["omega"], **inherited_roms["omega"]))  # merged pack
# sysbios ships only one of its two revisions; that must not make zeta look broken.
write_zip("sysbios", {"sb1.bin": bios["sysbios"]["sb1.bin"]})

def roms_xml(files):
    out = []
    for rom_name, data in files.items():
        crc = format(zlib.crc32(data) & 0xFFFFFFFF, "08x")
        out.append('    <rom name="%s" size="%d" crc="%s"/>' % (rom_name, len(data), crc))
    return out

def game_xml(name, files, sourcefile=None, cloneof=None, romof=None, is_bios=False):
    attrs = ' name="%s"' % name
    if sourcefile:
        attrs += ' sourcefile="%s"' % sourcefile
    if cloneof:
        attrs += ' cloneof="%s"' % cloneof
    if romof:
        attrs += ' romof="%s"' % romof
    if is_bios:
        attrs += ' isbios="yes"'
    return ['  <game%s>' % attrs] + roms_xml(files) + ["  </game>"]

# fbneo.dat: no driver field at all, exactly like the real FBNeo dats.
with open(os.path.join(work, "fbneo.dat"), "w", encoding="utf-8") as handle:
    lines = ['<?xml version="1.0"?>', "<datafile>"]
    for name in ("alpha", "delta", "theta", "iota"):
        lines.extend(game_xml(name, games[name]))
    lines.append("</datafile>")
    handle.write("\n".join(lines))

# mame2010.xml: carries the driver field, which is what fills in the fbneo gaps.
drivers = {"alpha": "capcom/cps1.cpp", "beta": "neogeo/neogeo.cpp",
           "gamma": "pgm/pgm.cpp", "delta": "pgm/pgm.cpp",
           "theta": "alpha68k/alpha68k.cpp", "iota": "alpha68k/alpha68k.cpp"}
bios_of = {"zeta": "sysbios", "eta": "gonebios"}
with open(os.path.join(work, "mame2010.xml"), "w", encoding="utf-8") as handle:
    lines = ['<?xml version="1.0"?>', "<mame>"]
    for name, driver in drivers.items():
        if name == "theta":
            # mame2010 wants one more file, so it is a different (incomplete) candidate.
            lines.extend(game_xml(name, dict(games[name], **{"t9.bin": b"theta-nine"}),
                                  sourcefile=driver))
            continue
        lines.extend(game_xml(name, games[name], sourcefile=driver))
    for name in ("zeta", "eta"):
        lines.extend(game_xml(name, dict(games[name], **inherited_roms[name]),
                              sourcefile="pgm/pgm.cpp", romof=bios_of[name]))
    for name, files in bios.items():
        lines.extend(game_xml(name, files, sourcefile="pgm/pgm.cpp", is_bios=True))
    lines.extend(game_xml("omega", games["omega"], sourcefile="capcom/cps1.cpp",
                          cloneof="alpha"))
    lines.append("</mame>")
    handle.write("\n".join(lines))
PY

DATS=("--dat" "$WORK/fbneo.dat" "--dat" "$WORK/mame2010.xml")

fail() {
    echo "FAIL: $1" >&2
    exit 1
}

echo "--- human output ---"
"$BIN" scan "$WORK/roms" "${DATS[@]}"
"$BIN" scan "$WORK/roms" "${DATS[@]}" > "$WORK/out.txt" 2>/dev/null

grep -q "^alpha.zip" "$WORK/out.txt" || fail "alpha not listed"
grep -q "^beta.zip" "$WORK/out.txt" || fail "beta not listed"
grep -q "^gamma.zip" "$WORK/out.txt" || fail "gamma not listed"
grep -q "stranger.zip" "$WORK/out.txt" && fail "stranger should be hidden without --all"

echo "--- all output ---"
"$BIN" scan "$WORK/roms" "${DATS[@]}" --all > "$WORK/all.txt" 2>/dev/null
grep -q "stranger.zip" "$WORK/all.txt" || fail "--all should include the unmatched archive"

echo "--- json output ---"
"$BIN" scan "$WORK/roms" "${DATS[@]}" --json > "$WORK/out.json" 2>/dev/null
python3 - "$WORK/out.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)

assert report["tool"] == "poniaident", report
assert report["dats"] == ["fbneo", "mame2010"], report["dats"]
archives = {item["path"].rsplit("/", 1)[-1]: item for item in report["archives"]}

def best(name):
    return archives[name]["candidates"][0]

# alpha is in both dats with identical content, so the first loaded dat wins the tie,
# while the driver (and therefore the system) comes from the other dat.
alpha = best("alpha.zip")
assert alpha["set"] == "alpha", alpha
assert alpha["core"] == "fbneo", alpha
assert alpha["system"] == "cps1", alpha
assert "from mame2010 dat" in alpha["core_reason"], alpha
assert alpha["confidence"] == "certain", alpha
assert alpha["missing"] == [], alpha

# beta only exists in the MAME dat, so nothing is enriched and the core follows that dat.
beta = best("beta.zip")
assert beta["set"] == "beta", beta
assert beta["core"] == "mame2010", beta
assert beta["system"] == "neogeo", beta
assert beta["confidence"] == "certain", beta

# gamma has one of its two roms, and the missing one belongs to no ancestor.
gamma = best("gamma.zip")
assert gamma["set"] == "gamma", gamma
assert gamma["system"] == "pgm", gamma
assert gamma["matched"] == 1 and gamma["expected"] == 2, gamma
assert gamma["missing"] == ["c2.bin"], gamma
assert gamma["confidence"] in ("weak", "probable", "unknown"), gamma

delta = best("delta.zip")
assert delta["set"] == "delta", delta
assert delta["core"] == "fbneo", delta
assert delta["system"] == "pgm", delta

# zeta borrows its bios roms from sysbios.zip, which only ships one of two revisions.
# The revision difference is not a defect, so the set is complete.
zeta = best("zeta.zip")
assert zeta["set"] == "zeta", zeta
assert zeta["matched"] == 2 and zeta["expected"] == 2, zeta
assert zeta["inherited"] == 1, zeta
assert zeta["missing"] == [], zeta
assert zeta["confidence"] == "certain", zeta

# eta needs a bios zip that is not there, so the bios rom stays in the missing list, and
# the engine names the zip the user has to add instead of only counting files.
eta = best("eta.zip")
assert eta["set"] == "eta", eta
assert "mb1.bin" in eta["missing"], eta
assert eta["confidence"] != "certain", eta
assert {"set": "gonebios", "missing": 1, "bios": True} in eta["needs"], eta

# A certain result carries no to-do list: there is nothing to act on.
assert alpha["needs"] == [], alpha

# omega.zip is a merged clone pack: alpha's files are in it, and both alpha and omega look
# complete. The archive name plus a complete set has to settle it, not the purity score.
omega = best("omega.zip")
assert omega["set"] == "omega", omega
assert omega["matched"] == 1 and omega["expected"] == 1, omega
assert omega["missing"] == [], omega

print("json checks passed")
PY

echo "--- identify one archive ---"
"$BIN" identify "$WORK/roms/alpha.zip" "${DATS[@]}" --json > "$WORK/one.json" 2>/dev/null
python3 - "$WORK/one.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
assert len(report["archives"]) == 1, report
assert report["archives"][0]["candidates"][0]["set"] == "alpha", report
print("identify single archive checks passed")
PY

# A single archive must also see the zips next to it, otherwise clicking one file in a GUI
# would always answer "missing roms".
"$BIN" identify "$WORK/roms/zeta.zip" "${DATS[@]}" --json > "$WORK/zeta.json" 2>/dev/null
python3 - "$WORK/zeta.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
zeta = report["archives"][0]["candidates"][0]
assert zeta["set"] == "zeta", zeta
assert zeta["inherited"] == 1, zeta
assert zeta["missing"] == [], zeta
print("identify folder aware checks passed")
PY

echo "--- core choice ---"
"$BIN" scan "$WORK/roms" "${DATS[@]}" --all --json > "$WORK/core.json" 2>/dev/null
python3 - "$WORK/core.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
by_name = {archive["path"].rsplit("/", 1)[-1]: archive for archive in report["archives"]}

alpha = by_name["alpha.zip"]["core_choice"]
assert alpha["core"] == "fbneo", alpha
cores_seen = [option["core"] for option in alpha["options"]]
assert len(cores_seen) == len(set(cores_seen)), "one entry per core: %s" % alpha
assert cores_seen[0] == "fbneo", alpha   # the app's default for cps1 hardware comes first
assert alpha["verified"] is True, alpha

theta = by_name["theta.zip"]["core_choice"]
assert [option["core"] for option in theta["options"]] == ["fbneo"], theta
assert theta["verified"] is True, theta

iota = by_name["iota.zip"]["core_choice"]
assert sorted(option["core"] for option in iota["options"]) == ["fbneo", "mame2010"], iota
assert iota["core"] == "fbneo", iota
assert iota["verified"] is True, iota

unknown = by_name["stranger.zip"]["core_choice"]
assert unknown["inferred"] is True, unknown
assert unknown["core"] == "fbneo", unknown
assert unknown["verified"] is False, unknown
print("core choice checks passed")
PY

echo "--- broken input ---"
printf 'this is not a zip' > "$WORK/roms/broken.zip"
if "$BIN" identify "$WORK/roms/broken.zip" "${DATS[@]}" > /dev/null 2>&1; then
    fail "a non-zip file should not be reported as a successful identification"
fi

echo "smoke: OK"
