"""Classifies a rom sample by which dat recognises it, and reports where the misses sit."""

import collections
import json
import os
import subprocess
import sys

BIN = "build/poniaident"
ROMS = sys.argv[1] if len(sys.argv) > 1 else "sample300"
BASE = "."
DATS = {
    "fbneo": os.path.join(BASE, "FBNeo_-_Arcade.dat"),
    "mame2010": os.path.join(BASE, "mame2010.xml"),
    "mame2003_plus": os.path.join(BASE, "mame2003-plus.xml"),
}


def scan(dat):
    out = subprocess.run([BIN, "scan", ROMS, "--dat", dat, "--json", "--all"],
                         capture_output=True, text=True, check=True).stdout
    report = json.loads(out)
    result = {}
    for archive in report["archives"]:
        name = archive["path"].rsplit("/", 1)[-1]
        result[name] = archive["candidates"][0] if archive["candidates"] else None
    return result


per_core = {core: scan(dat) for core, dat in DATS.items()}
names = sorted(per_core["fbneo"].keys())

# Optional name filter, so a folder that was extended with parent zips can be measured on
# the same game list as the folder without them.
if len(sys.argv) > 2:
    keep = set()
    with open(sys.argv[2], encoding="utf-8") as handle:
        next(handle)
        for line in handle:
            keep.add(line.split(",")[0].strip().lower())
    names = [n for n in names if n.lower() in keep]
    print("filtered to %d archives by %s" % (len(names), os.path.basename(sys.argv[2])))


def state(best):
    if not best:
        return "none"
    if best["confidence"] in ("certain", "probable"):
        return best["confidence"]
    return "weak"


ok = ("certain", "probable")
rows = []
bios_rows = []
for name in names:
    fb, m10, m03 = (per_core[c].get(name) for c in ("fbneo", "mame2010", "mame2003_plus"))
    row = {"name": name, "fbneo": state(fb), "mame2010": state(m10), "mame2003_plus": state(m03),
           "fbneo_set": fb["set"] if fb else None,
           "fbneo_complete": bool(fb and fb["completeness"] >= 0.999),
           "fbneo_conf": fb["confidence"] if fb else None,
           "missing": (fb or {}).get("missing") or [],
           "needs": ((fb or {}).get("needs") or [])}
    if fb and fb.get("bios"):
        bios_rows.append(row)
    else:
        rows.append(row)

a = [r for r in rows if r["fbneo"] in ok]
b = [r for r in rows if r["fbneo"] not in ok and (r["mame2010"] in ok or r["mame2003_plus"] in ok)]
c = [r for r in rows if r["fbneo"] not in ok and r["mame2010"] not in ok and r["mame2003_plus"] not in ok]
complete = [r for r in rows if r["fbneo_complete"]]

total = len(rows)
print("games: %d, bios archives set aside: %d" % (total, len(bios_rows)))
print("A  runs on fbneo dat      : %4d %5.1f%%" % (len(a), 100.0 * len(a) / total))
print("B  only mame dat knows it : %4d %5.1f%%" % (len(b), 100.0 * len(b) / total))
print("C  nobody knows it        : %4d %5.1f%%" % (len(c), 100.0 * len(c) / total))
print("complete against fbneo    : %4d %5.1f%%" % (len(complete), 100.0 * len(complete) / total))

# A set is recognised when the engine names it, even if files are missing: "you have
# captcommr1 and it is missing 21 files" is a result, "unknown" is not.
recognised = [r for r in rows if r["fbneo"] != "none"]
named = [r for r in rows if r["fbneo_set"] and r["name"][:-4].lower() == r["fbneo_set"].lower()]
print("recognised (any confidence): %4d %5.1f%%" % (len(recognised), 100.0 * len(recognised) / total))
print("named exactly as the file  : %4d %5.1f%%" % (len(named), 100.0 * len(named) / total))
print("unrecognised (no candidate): %4d %5.1f%%" % (
    total - len(recognised), 100.0 * (total - len(recognised)) / total))

needs_other = [r for r in recognised if r["needs"] and any(g["set"].lower() != (r["fbneo_set"] or "").lower()
                                                           for g in r["needs"])]
own_only = [r for r in recognised if r["missing"] and r not in needs_other]
print("recognised but needs another zip : %4d" % len(needs_other))
print("recognised with own files missing: %4d" % len(own_only))
top = collections.Counter()
for r in needs_other:
    for g in r["needs"]:
        if g["set"].lower() != (r["fbneo_set"] or "").lower():
            top[g["set"]] += 1
print("most wanted zips:", top.most_common(8))

print("\n--- B (fbneo misses, mame has it) ---")
for r in b:
    print("  %-14s fbneo=%-6s m10=%-9s m03=%-9s" % (r["name"], r["fbneo"], r["mame2010"], r["mame2003_plus"]))

print("\n--- C (nobody) ---")
for r in c:
    print("  %-14s fbneo=%-6s m10=%-9s m03=%-9s miss=%s" % (
        r["name"], r["fbneo"], r["mame2010"], r["mame2003_plus"], r["missing"][:3]))

print("\n--- bios archives the engine set aside ---")
for r in bios_rows:
    print("  %-14s %s" % (r["name"], r["fbneo_set"]))

names_missing = collections.Counter()
for r in c:
    for m in r["missing"]:
        names_missing[m] += 1
print("\ntop missing files among C:", names_missing.most_common(6))
