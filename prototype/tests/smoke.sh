#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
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
assert alpha["reason"] == {"code": "matched_dat_driver_from", "args": ["fbneo", "cps1", "mame2010"]}, alpha
assert "from the mame2010 dat" in alpha["core_reason"], alpha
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

echo "--- L3 results reorder cores ---"
# Through the whole identify path (fallbacks included): a core real runs show failing on this content
# has to end up behind the others, not stay first because the list was short when L3 was applied.
python3 - "$WORK/one.json" "$WORK/l3.tsv" <<'PY'
import json
import sys

archive = json.load(open(sys.argv[1], encoding="utf-8"))["archives"][0]
key = archive["l3_key"]
options = [o["core"] for o in archive["core_choice"]["options"]]
assert key["hash"] and key["romset"] == "alpha", key
assert len(options) > 1, options
with open(sys.argv[2], "w", encoding="utf-8") as out:
    out.write("romset\thash_algo\thash\tcore\tok\tfails\ttarget\tsource\n")
    out.write("\t".join([key["romset"], key["hash_algo"], key["hash"], options[0], "0", "3",
                         "android-v8a", "smoke"]) + "\n")
open(sys.argv[2] + ".first", "w").write(options[0])
PY
"$BIN" identify "$WORK/roms/alpha.zip" "${DATS[@]}" --l3 "$WORK/l3.tsv" --json > "$WORK/one_l3.json" 2>/dev/null
python3 - "$WORK/one_l3.json" "$(cat "$WORK/l3.tsv.first")" <<'PY'
import json
import sys

choice = json.load(open(sys.argv[1], encoding="utf-8"))["archives"][0]["core_choice"]
first = sys.argv[2]
options = choice["options"]
assert options[-1]["core"] == first and options[-1]["l3_verdict"] == "fails", options
assert options[-1]["l3_fails"] == 3 and options[-1]["l3_ok"] == 0, options[-1]
assert choice["core"] != first, choice
assert any(n["code"] == "l3_fails_on_core" for n in choice["notes"]), choice["notes"]
assert options[-1]["l3_targets"] == ["android-v8a"], options[-1]
print("L3 reorder checks passed")
PY

echo "--- dependencies and resolution in the identify JSON ---"
# With an L1 index, every archive also carries its dependencies and the one answer from every layer.
printf 'alpha\tcapcom/cps1.cpp\n' > "$WORK/index.tsv"
printf 'alpha\tnowhere_bios\tbios\n' > "$WORK/romset_dependencies.tsv"
"$BIN" identify "$WORK/roms/alpha.zip" "${DATS[@]}" --index "$WORK/index.tsv" --l3 "$WORK/l3.tsv" \
    --target android-v8a --json > "$WORK/one_resolved.json" 2>/dev/null
python3 - "$WORK/one_resolved.json" "$(cat "$WORK/l3.tsv.first")" <<'PY'
import json
import sys

archive = json.load(open(sys.argv[1], encoding="utf-8"))["archives"][0]
deps = archive["dependencies"]
assert len(deps) == 1 and deps[0]["name"] == "nowhere_bios" and deps[0]["kind"] == "bios", deps
assert deps[0]["found"] is False and deps[0]["needed"] in ("likely", "no"), deps
resolution = archive["resolution"]
assert resolution["core"] and resolution["core"] != sys.argv[2], resolution   # the failing core is not first
assert [layer["layer"] for layer in resolution["layers"]] == ["L0", "L1", "L2", "L3"], resolution["layers"]
assert resolution["layers"][3]["used"] is True, resolution["layers"]
print("dependency and resolution checks passed")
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
assert [o["core"] for o in theta["options"] if not o["guess"]] == ["fbneo"], theta
assert len(theta["options"]) == 3 and theta["options"][0]["guess"] is False, theta   # padded with blind fallbacks
assert theta["verified"] is True, theta

iota = by_name["iota.zip"]["core_choice"]
assert sorted(o["core"] for o in iota["options"] if not o["guess"]) == ["fbneo", "mame2010"], iota
assert iota["core"] == "fbneo", iota
assert iota["verified"] is True, iota

unknown = by_name["stranger.zip"]["core_choice"]
assert unknown["inferred"] is True, unknown
assert unknown["core"] == "fbneo", unknown
assert unknown["verified"] is False, unknown
print("core choice checks passed")
PY

echo "--- split packages ---"
python3 - "$WORK/split" <<'PY'
import os
import sys
import zipfile
import zlib

work = sys.argv[1]
roms = os.path.join(work, "roms")
os.makedirs(roms, exist_ok=True)

r1 = b"base-one"
r2 = b"base-two"
r3 = b"clone-only"

def write_zip(folder, name, files):
    with zipfile.ZipFile(os.path.join(folder, name + ".zip"), "w", zipfile.ZIP_STORED) as arc:
        for rom, data in files.items():
            arc.writestr(rom, data)

def rom_xml(rom, data):
    return '    <rom name="%s" size="%d" crc="%08x"/>' % (
        rom, len(data), zlib.crc32(data) & 0xFFFFFFFF)

# basej is a clone of base. Its own rom list repeats base's roms (as a MAME dat does) but only
# r3 differs, so a split zip ships r3 alone.
with open(os.path.join(work, "split.dat"), "w", encoding="utf-8") as handle:
    handle.write("\n".join([
        '<?xml version="1.0"?>', "<datafile>",
        '  <game name="base">', rom_xml("r1.bin", r1), rom_xml("r2.bin", r2), "  </game>",
        '  <game name="basej" cloneof="base" romof="base">',
        rom_xml("r1.bin", r1), rom_xml("r3.bin", r3), "  </game>",
        "</datafile>", ""]))

write_zip(roms, "basej", {"r3.bin": r3})
PY

"$BIN" scan "$WORK/split/roms" --dat "$WORK/split/split.dat" --all --json > "$WORK/split.json" 2>/dev/null
python3 - "$WORK/split.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
best = report["archives"][0]["candidates"][0]
assert best["set"] == "basej", best
assert best["split_package"] is True, best
assert best["needs_parent"] == "base", best
assert best["confidence"] == "certain", best
choice = report["archives"][0]["core_choice"]
assert choice["verified"] is False, choice   # it cannot run until the parent zip is there
print("split package identified, parent missing")
PY

python3 - "$WORK/split/roms" <<'PY'
import os
import sys
import zipfile

folder = sys.argv[1]
with zipfile.ZipFile(os.path.join(folder, "base.zip"), "w", zipfile.ZIP_STORED) as arc:
    arc.writestr("r1.bin", b"base-one")
    arc.writestr("r2.bin", b"base-two")
PY

"$BIN" scan "$WORK/split/roms" --dat "$WORK/split/split.dat" --all --json > "$WORK/split2.json" 2>/dev/null
python3 - "$WORK/split2.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
by_name = {archive["path"].rsplit("/", 1)[-1]: archive for archive in report["archives"]}
best = by_name["basej.zip"]["candidates"][0]
assert best["set"] == "basej", best
assert best["completeness"] >= 0.999, best
assert best["split_package"] is False, best   # with the parent here it is a normal complete set
assert by_name["basej.zip"]["core_choice"]["verified"] is True, by_name["basej.zip"]["core_choice"]
print("split package complete once the parent zip is present")
PY

echo "--- name relation ---"
"$BIN" identify "$WORK/roms/stranger.zip" "${DATS[@]}" --json > "$WORK/stranger.json" 2>/dev/null || true
python3 - "$WORK/stranger.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
archive = report["archives"][0]
# stranger shares no file with any set, so there is no relation to report either: the name
# has to be a real dat set for the relation rule to fire.
for candidate in archive["candidates"]:
    assert candidate["relation_only"] is False, candidate
print("no relation invented out of thin air")
PY

echo "--- bios, alias, system ---"
python3 - "$WORK/pick" <<'PY'
import os
import sys
import zipfile
import zlib

work = sys.argv[1]
roms = os.path.join(work, "roms")
os.makedirs(roms, exist_ok=True)

hw = b"hw-rom"
k1 = b"k-one"
k2 = b"k-two"
k3 = b"k-three"

def rom_xml(rom, data):
    return '    <rom name="%s" size="%d" crc="%08x"/>' % (
        rom, len(data), zlib.crc32(data) & 0xFFFFFFFF)

def write_zip(name, files):
    with zipfile.ZipFile(os.path.join(roms, name + ".zip"), "w", zipfile.ZIP_STORED) as arc:
        for rom, data in files.items():
            arc.writestr(rom, data)

# A bios borrowed through romof by many games is what the engine calls a hardware set; it has
# to stay identifiable as the bios, because that is the zip the user must not throw away.
lines = ['<?xml version="1.0"?>', "<datafile>",
         '  <game name="hw1" isbios="yes">', rom_xml("hw.bin", hw), "  </game>"]
for i in range(9):
    lines += ['  <game name="g%02d" romof="hw1">' % i,
              rom_xml("g%02d.bin" % i, ("game-%d" % i).encode()), "  </game>"]
lines += ['  <game name="kw">', rom_xml("k1.bin", k1), rom_xml("k2.bin", k2),
          "  </game>", "</datafile>", ""]
with open(os.path.join(work, "mame2010.xml"), "w", encoding="utf-8") as handle:
    handle.write("\n".join(lines))

# The same set under the other dat family, with one file spelled differently.
lines = ['<?xml version="1.0"?>', "<datafile>", '  <game name="kw">',
         rom_xml("k1.bin", k1), rom_xml("k3.bin", k3), "  </game>", "</datafile>", ""]
with open(os.path.join(work, "fbneo.dat"), "w", encoding="utf-8") as handle:
    handle.write("\n".join(lines))

write_zip("hw1", {"hw.bin": hw})
# Named after nothing any dat describes, but byte for byte the MAME set kw.
write_zip("notindat", {"k1.bin": k1, "k2.bin": k2})
# The FBNeo flavour of kw, so --system has something to choose between.
write_zip("kw", {"k1.bin": k1, "k3.bin": k3})
PY

"$BIN" identify "$WORK/pick/roms/hw1.zip" --dat "$WORK/pick/mame2010.xml" --json > "$WORK/pick/hw.json" 2>/dev/null
python3 - "$WORK/pick/hw.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    best = json.load(handle)["archives"][0]["candidates"][0]
assert best["set"] == "hw1", best
assert best["bios"] is True, best   # borrowed by nine games, still a bios
print("bios identified, not skipped as hardware")
PY

"$BIN" identify "$WORK/pick/roms/notindat.zip" --dat "$WORK/pick/mame2010.xml" --dat "$WORK/pick/fbneo.dat" --json > "$WORK/pick/alias.json" 2>/dev/null
python3 - "$WORK/pick/alias.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    best = json.load(handle)["archives"][0]["candidates"][0]
assert best["alias"] is True, best
assert best["alias_exact"] is True, best
assert best["set"] == "kw", best
assert best["confidence"] == "certain", best   # identical content under another name
print("renamed copy flagged, still runnable")
PY

"$BIN" scan "$WORK/pick/roms" --dat "$WORK/pick/mame2010.xml" --dat "$WORK/pick/fbneo.dat" --system fbneo --json > "$WORK/pick/sys.json" 2>/dev/null
python3 - "$WORK/pick/sys.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
row = [a for a in report["archives"] if a["path"].endswith("kw.zip")][0]
assert row["core_choice"]["core"] == "fbneo", row["core_choice"]
assert row["candidates"][0]["completeness"] > 0.999, row["candidates"][0]
print("--system follows the folder, not the load order")
PY

echo "--- revision, dat ratings, fallbacks ---"
python3 - "$WORK/rev" <<'PY'
import os
import sys
import zipfile
import zlib

work = sys.argv[1]
roms = os.path.join(work, "roms")
os.makedirs(roms, exist_ok=True)

def content(tag, index):
    return ("%s-%d" % (tag, index)).encode()

def rom_xml(name, data, status=""):
    extra = ' status="%s"' % status if status else ""
    return '    <rom name="%s" size="%d" crc="%08x"%s/>' % (
        name, len(data), zlib.crc32(data) & 0xFFFFFFFF, extra)

def game(name, files, driver, flagged=None):
    lines = ['  <game name="%s">' % name, '    <driver status="%s"/>' % driver]
    for rom, data in files.items():
        lines.append(rom_xml(rom, data, "baddump" if rom == flagged else ""))
    lines.append("  </game>")
    return lines

def write_zip(name, files):
    with zipfile.ZipFile(os.path.join(roms, name + ".zip"), "w", zipfile.ZIP_STORED) as arc:
        for rom, data in files.items():
            arc.writestr(rom, data)

def ten(tag):
    return {"r%d.bin" % i: content(tag, i) for i in range(10)}

hero = ten("hero")
slow = ten("slow")
flaw = ten("flaw")
cheap = ten("cheap")

fbneo = ['<?xml version="1.0"?>', "<datafile>"]
fbneo += game("hero", hero, "good")
fbneo += game("slow", slow, "good")
fbneo += game("flaw", flaw, "good", flagged="r3.bin")
fbneo += game("cheap", cheap, "good")
fbneo += ["</datafile>", ""]

mame = ['<?xml version="1.0"?>', "<datafile>"]
mame += game("slow", slow, "preliminary")
mame += ["</datafile>", ""]

with open(os.path.join(work, "fbneo.dat"), "w", encoding="utf-8") as handle:
    handle.write("\n".join(fbneo))
with open(os.path.join(work, "mame2010.xml"), "w", encoding="utf-8") as handle:
    handle.write("\n".join(mame))

# hero.zip: every file name of the set is there, but six of the ten have other content.
patched = dict(hero)
for i in range(6):
    patched["r%d.bin" % i] = b"patched-%d" % i
write_zip("hero", patched)

# patchedcopy.zip: same patched files, but the archive name is not a set in any dat.
write_zip("patchedcopy", patched)

# cheap.zip: carries the set's name but only three of its ten files, all with other content.
write_zip("cheap", {"r0.bin": b"x0", "r1.bin": b"x1", "r2.bin": b"x2"})

write_zip("slow", slow)
write_zip("flaw", flaw)
PY

"$BIN" scan "$WORK/rev/roms" --dat "$WORK/rev/mame2010.xml" --dat "$WORK/rev/fbneo.dat" --all --json > "$WORK/rev.json" 2>/dev/null
python3 - "$WORK/rev.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
by_name = {a["path"].rsplit("/", 1)[-1]: a for a in report["archives"]}

# A revision: the name is a set, the file names are the set's, the content is not.
hero = by_name["hero.zip"]
best = hero["candidates"][0]
assert best["set"] == "hero" and best["revised"] is True, best
assert best["confidence"] == "probable", best
assert best["changed"] == 6, best
assert hero["core_choice"]["core"] == "fbneo", hero["core_choice"]
assert hero["core_choice"]["verified"] is False, hero["core_choice"]   # never sold as verified
assert hero["core_choice"]["reason_msg"]["code"] == "revision_of_set", hero["core_choice"]
assert hero["core_choice"]["reason_msg"]["args"][:2] == ["hero", "6"], hero["core_choice"]
assert "translation or patch" in hero["core_choice"]["reason"], hero["core_choice"]

# The same files under a name no dat has are not promoted to anything.
copy = by_name["patchedcopy.zip"]
assert not any(c["revised"] for c in copy["candidates"]), copy["candidates"]

# A zip that merely carries the name of a set but few of its files is not a revision.
cheap = by_name["cheap.zip"]
assert not any(c["revised"] for c in cheap["candidates"]), cheap["candidates"]

# The dat's own rating decides between two cores that both take the romset.
slow = by_name["slow.zip"]
assert slow["core_choice"]["core"] == "fbneo", slow["core_choice"]   # mame2010 loads first but rates it preliminary
ratings = {o["core"]: o["driver_status"] for o in slow["core_choice"]["options"] if not o["guess"]}
assert ratings == {"fbneo": "good", "mame2010": "preliminary"}, ratings
assert slow["core_choice"]["options"][0]["core"] == "fbneo", slow["core_choice"]

# A known-bad dump is reported, a clean set is not.
flaw = by_name["flaw.zip"]
assert flaw["candidates"][0]["baddump"] == 1, flaw["candidates"][0]
assert "known_bad_dump" in [n["code"] for n in flaw["core_choice"]["notes"]], flaw["core_choice"]
assert "known-bad dump" in flaw["core_choice"]["note"], flaw["core_choice"]
assert by_name["slow.zip"]["candidates"][0]["baddump"] == 0

# Every answer carries at most three cores, and only dat-backed ones come before guesses.
for archive in report["archives"]:
    options = archive["core_choice"]["options"]
    assert len(options) <= 3, options
    seen_guess = False
    for option in options:
        if option["guess"]:
            seen_guess = True
        else:
            assert not seen_guess, options
print("revision, dat ratings and fallbacks checks passed")
PY

echo "--- mame listxml, merged packs ---"
mkdir -p "$WORK/lx/roms"
python3 - "$WORK/lx" <<'PY'
import os
import sys
import zipfile
import zlib

work = sys.argv[1]
roms = os.path.join(work, "roms")

def crc(data):
    return "%08x" % (zlib.crc32(data) & 0xFFFFFFFF)

def rom(name, data):
    return '\t\t<rom name="%s" size="%d" crc="%s"/>' % (name, len(data), crc(data))

pa = {"p1.bin": b"parent-one", "p2.bin": b"parent-two"}
ca = {"c1.bin": b"clone-only"}
other = {"o1.bin": b"other-one"}
stray = {"s1.bin": b"stranger"}

# MAME's own listxml: a self closing <softwarelist/> sits inside a machine and has no end tag.
# The machines after it must still be read.
lines = ['<?xml version="1.0"?>', "<mame build=\"x\">",
         '\t<machine name="first" sourcefile="a/b.cpp">',
         '\t\t<softwarelist tag="cart_list" name="vc4000" status="original"/>',
         "\t</machine>",
         '\t<machine name="mrg" sourcefile="cps1.cpp">']
lines += [rom(n, d) for n, d in pa.items()]
lines += ["\t</machine>",
          '\t<machine name="mrgc" cloneof="mrg" romof="mrg" sourcefile="cps1.cpp">']
lines += [rom(n, d) for n, d in pa.items()]
lines += [rom(n, d) for n, d in ca.items()]
lines += ["\t</machine>",
          '\t<machine name="dev1" isdevice="yes">']
lines += [rom(n, d) for n, d in stray.items()]
lines += ["\t</machine>",
          '\t<machine name="lone" sourcefile="cps1.cpp">']
lines += [rom(n, d) for n, d in other.items()]
lines += ["\t</machine>", "</mame>", ""]
with open(os.path.join(work, "mame.xml"), "w", encoding="utf-8") as handle:
    handle.write("\n".join(lines))

def write_zip(name, files):
    with zipfile.ZipFile(os.path.join(roms, name + ".zip"), "w", zipfile.ZIP_STORED) as arc:
        for n, d in files.items():
            arc.writestr(n, d)

merged = dict(pa)
merged.update(ca)
write_zip("mrg", merged)                       # the parent's files plus its clone's: a merged pack
unrelated = dict(pa)
unrelated.update(stray)
write_zip("mrg2", unrelated)                   # same, but the extra file is a device's, not a clone's
padded = dict(merged)
padded.update(other)
write_zip("mrgx", padded)                      # a complete set plus a stranger's file, under a name that is no set
write_zip("lone", other)
PY

"$BIN" scan "$WORK/lx/roms" --dat "$WORK/lx/mame.xml" --all --full-mame --json > "$WORK/lx.json" 2>/dev/null
"$BIN" scan "$WORK/lx/roms" --dat "$WORK/lx/mame.xml" --all --json > "$WORK/lx_off.json" 2>/dev/null
python3 - "$WORK/lx.json" "$WORK/lx_off.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
by_name = {a["path"].rsplit("/", 1)[-1]: a for a in report["archives"]}

# The set after the self closing softwarelist was read, and the dat maps to the full MAME core.
lone = by_name["lone.zip"]
assert lone["candidates"][0]["set"] == "lone", lone["candidates"]
assert lone["core_choice"]["core"] == "mamearcade", lone["core_choice"]
assert lone["core_choice"]["options"][0]["available"] is True, lone["core_choice"]
# Full MAME switched off (the default): the set is still identified, but the only core with a dat
# answer is left out and fbneo comes first as a blind guess.
off = {a["path"].rsplit("/", 1)[-1]: a for a in json.load(open(sys.argv[2], encoding="utf-8"))["archives"]}["lone.zip"]
assert off["candidates"][0]["set"] == "lone", off["candidates"]
assert off["core_choice"]["core"] == "fbneo" and off["core_choice"]["options"][0]["guess"], off["core_choice"]
assert all(o["core"] != "mamearcade" for o in off["core_choice"]["options"]), off["core_choice"]
assert off["core_choice"]["reason_msg"]["code"] == "full_mame_off", off["core_choice"]

# A parent's files plus its clone's are a merged pack, and a complete one.
mrg = by_name["mrg.zip"]["candidates"][0]
assert mrg["set"] == "mrg" and mrg["merged"] is True and mrg["extras"] == 1, mrg
assert mrg["confidence"] == "certain", mrg

# An extra file that belongs to nothing in the family is not explained away.
mrg2 = by_name["mrg2.zip"]["candidates"][0]
assert mrg2["merged"] is False, mrg2

# Complete content under a name that is not the set's: never promoted to certain, never merged.
mrgx = by_name["mrgx.zip"]
for candidate in mrgx["candidates"]:
    assert candidate["merged"] is False, candidate
    assert candidate["confidence"] != "certain", candidate
print("listxml and merged pack checks passed")
PY

echo "--- answer pack ---"
"$BIN" pack "$WORK/answers.pidb" "${DATS[@]}" > "$WORK/pack.out"
grep -q "sets from 2 dat" "$WORK/pack.out" || fail "pack summary missing"
"$BIN" scan "$WORK/roms" "${DATS[@]}" --all --json > "$WORK/via_dat.json" 2>/dev/null
"$BIN" scan "$WORK/roms" --pack "$WORK/answers.pidb" --all --json > "$WORK/via_pack.json" 2>/dev/null
cmp -s "$WORK/via_dat.json" "$WORK/via_pack.json" || fail "a pack must answer exactly like the dats it was built from"

# A pack that is damaged or not a pack is refused, never half read.
head -c 40 "$WORK/answers.pidb" > "$WORK/cut.pidb"
if "$BIN" scan "$WORK/roms" --pack "$WORK/cut.pidb" > /dev/null 2>&1; then fail "a truncated pack was accepted"; fi
printf 'not a pack at all, just text' > "$WORK/text.pidb"
if "$BIN" scan "$WORK/roms" --pack "$WORK/text.pidb" > /dev/null 2>&1; then fail "a non-pack file was accepted"; fi

# Without --dat or --pack the pack next to the program is used.
mkdir -p "$WORK/bin"
cp "$BIN" "$WORK/bin/poniaident"
cp "$WORK/answers.pidb" "$WORK/bin/poniaident.pidb"
"$WORK/bin/poniaident" scan "$WORK/roms" --all --json > "$WORK/via_default.json" 2>/dev/null
cmp -s "$WORK/via_dat.json" "$WORK/via_default.json" || fail "the default pack next to the program was not used"
echo "answer pack checks passed"

echo "--- recursive scan and line output ---"
mkdir -p "$WORK/tree/a" "$WORK/tree/b/c"
cp "$WORK/roms/alpha.zip" "$WORK/tree/a/"
cp "$WORK/roms/beta.zip" "$WORK/tree/b/c/"
"$BIN" scan "$WORK/tree" --pack "$WORK/answers.pidb" --json > "$WORK/flat.json" 2>/dev/null
"$BIN" scan "$WORK/tree" -r --pack "$WORK/answers.pidb" --json > "$WORK/deep.json" 2>/dev/null
"$BIN" scan "$WORK/tree" -r --pack "$WORK/answers.pidb" --ndjson > "$WORK/lines.ndjson" 2>/dev/null
python3 - "$WORK/flat.json" "$WORK/deep.json" "$WORK/lines.ndjson" <<'PY'
import json
import sys

flat = json.load(open(sys.argv[1], encoding="utf-8"))
deep = json.load(open(sys.argv[2], encoding="utf-8"))
assert flat["archives"] == [], "without --recursive only the top folder is read"
names = sorted(a["path"].rsplit("/", 1)[-1] for a in deep["archives"])
assert names == ["alpha.zip", "beta.zip"], names

lines = [json.loads(line) for line in open(sys.argv[3], encoding="utf-8") if line.strip()]
kinds = [line["type"] for line in lines]
assert kinds[0] == "header" and kinds[-1] == "summary", kinds
assert kinds.count("archive") == 2 and kinds.count("folder") == 2, kinds
# every folder line comes right after the archives of that folder
assert kinds == ["header", "archive", "folder", "archive", "folder", "summary"], kinds
assert lines[-1]["archives"] == 2 and lines[-1]["certain"] + lines[-1]["probable"] >= 1, lines[-1]
assert lines[1]["core_choice"]["reason_msg"]["code"], lines[1]
print("recursive scan and line output checks passed")
PY

echo "--- collection layout ---"
LAY="$WORK/layout"
mkdir -p "$LAY/pg/Roms/A" "$LAY/pg/bios" "$LAY/pg/NESH" "$LAY/ee/arcade" "$LAY/ee/bios" "$LAY/ee/supergrafx" "$LAY/bare/arcade"
cat > "$LAY/pg/Roms/A/metadata.pegasus.txt" <<'META'
collection: T
launch: retroarch -L cores/fbalpha_libretro.dll {file.path}

game: G1
file: a.zip

game: G2
file: b.zip
launch: x -L cores/mame2003_plus_libretro.dll

game: G3
file: c.zip
launch: x -L cores/snes9x_libretro.dll
META
printf '<gameList></gameList>' > "$LAY/ee/arcade/gamelist.xml"
"$BIN" survey "$LAY/pg" --json > "$WORK/pg.json"
"$BIN" survey "$LAY/ee" --json > "$WORK/ee.json"
"$BIN" survey "$LAY/bare" --json > "$WORK/bare.json"
python3 - "$WORK/pg.json" "$WORK/ee.json" "$WORK/bare.json" <<'PY'
import json
import sys

pg, ee, bare = (json.load(open(p, encoding="utf-8")) for p in sys.argv[1:4])
assert pg["layout"] == "pegasus" and ee["layout"] == "emuelec" and bare["layout"] == "bare"
kinds = {f["name"]: f for f in pg["folders"]}
assert kinds["bios"]["kind"] == "infrastructure", kinds
assert kinds["NESH"]["kind"] == "other_system" and kinds["NESH"]["system"] == "nes", kinds
assert pg["pegasus"]["games"] == 3 and pg["pegasus"]["declared"] == 3, pg
# a game's own launch wins over the collection's; fbalpha is the fbneo family
assert pg["pegasus"]["cores"] == {"fbneo": 1, "mame2003_plus": 1, "snes9x": 1}, pg
ee_kinds = {f["name"]: f for f in ee["folders"]}
assert ee_kinds["arcade"]["kind"] == "arcade_open" and ee_kinds["arcade"]["dat_family"] == "", ee_kinds
assert ee_kinds["supergrafx"]["system"] == "supergrafx", ee_kinds
print("layout checks passed")
PY

echo "--- pegasus plan ---"
PL="$WORK/plan"
mkdir -p "$PL/Roms"
cp "$WORK/roms/alpha.zip" "$PL/Roms/fb.zip"
cp "$WORK/roms/alpha.zip" "$PL/Roms/mm.zip"
printf 'x' > "$PL/Roms/other.zip"
cat > "$PL/Roms/metadata.pegasus.txt" <<'META'
collection: P
launch: r -L cores/fbneo_libretro.dll {file.path}

game: Declared
file: fb.zip

game: ByDat
file: mm.zip
launch: r -L cores/mame2010_libretro.dll {file.path}

game: Other
file: other.zip
launch: r -L cores/snes9x_libretro.dll {file.path}

game: Gone
file: gone.zip
META
"$BIN" plan "$PL" --pack "$WORK/answers.pidb" --json > "$WORK/plan.json"
python3 - "$WORK/plan.json" <<'PY'
import json
import sys

plan = json.load(open(sys.argv[1], encoding="utf-8"))
games = {g["game"]: g for g in plan["games"]}
# fbneo declared: taken at its word, no dat is consulted
assert games["Declared"]["how"] == "declared" and games["Declared"]["core"] == "fbneo", games["Declared"]
assert "identification" not in games["Declared"], games["Declared"]
# a mame family game goes through the pack
assert games["ByDat"]["how"] == "dat" and "identification" in games["ByDat"], games["ByDat"]
# other cores are reported as declared, never matched against dats
assert games["Other"]["how"] == "declared" and games["Other"]["core"] == "snes9x", games["Other"]
assert games["Gone"]["how"] == "missing", games["Gone"]
assert plan["summary"] == {"declared": 2, "dat": 1, "missing": 1, "unsupported": 0}, plan["summary"]
print("plan checks passed")
PY

echo "--- broken input ---"
printf 'this is not a zip' > "$WORK/roms/broken.zip"
if "$BIN" identify "$WORK/roms/broken.zip" "${DATS[@]}" > /dev/null 2>&1; then
    fail "a non-zip file should not be reported as a successful identification"
fi

echo "smoke: OK"
