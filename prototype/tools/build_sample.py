"""Builds a deterministic stratified sample of the real rom collections.

Keeps unique set names (the same stem in two collection folders is the same game), samples
proportionally per folder, and always carries the bios zips that the dat calls isbios so the
parent/bios inheritance can be measured instead of guessed.
"""

import os
import re
import sys
import tarfile
import io

ROOT = r"D:\Temp\Pegasus G\安卓临时文件夹\Roms"
STAGE = r"D:\Temp\xTemp\pid300\sample300"
TAR = r"D:\Temp\xTemp\pid300\sample300.tar"
DAT = r"D:\Temp\xTemp\pid300\FBNeo_-_Arcade.dat"
TARGET = 300
SIZE_CAP = 12 * 1024 * 1024

bios_names = set()
pattern = re.compile(r'<game[^>]*isbios="yes"[^>]*name="([^"]+)"')
pattern_alt = re.compile(r'<game[^>]*name="([^"]+)"[^>]*isbios="yes"')
with io.open(DAT, encoding="utf-8", errors="replace") as handle:
    for line in handle:
        m = pattern.search(line) or pattern_alt.search(line)
        if m:
            bios_names.add(m.group(1).lower())
print("bios sets in dat:", len(bios_names))

folders = [d for d in sorted(os.listdir(ROOT)) if os.path.isdir(os.path.join(ROOT, d))]
arcade = [d for d in folders if d.upper().startswith(("FBNEO", "MAME"))]
per_folder = {}
for folder in arcade:
    zips = []
    for base, _dirs, files in os.walk(os.path.join(ROOT, folder)):
        for name in files:
            if not name.lower().endswith(".zip"):
                continue
            path = os.path.join(base, name)
            try:
                size = os.path.getsize(path)
            except OSError:
                continue
            if size < 1024 or size > SIZE_CAP:
                continue
            zips.append((name.lower(), path, size))
    zips.sort()
    per_folder[folder] = zips
    print("%-16s %4d usable" % (folder, len(zips)))

total_usable = sum(len(v) for v in per_folder.values())
print("total usable:", total_usable)

chosen = {}
chosen_bios = []
for folder, zips in per_folder.items():
    quota = max(4, round(len(zips) * TARGET / total_usable))
    if not zips:
        continue
    stride = len(zips) / float(quota)
    picked = [zips[min(len(zips) - 1, int(i * stride))] for i in range(quota)]
    for name, path, size in picked:
        stem = name[:-4]
        if stem in bios_names:
            chosen_bios.append((stem, path))
            continue
        if stem in chosen:
            continue
        chosen[stem] = (path, size, folder)

print("sampled roms:", len(chosen), "bios from sample:", len(chosen_bios))

# Bios zips the sample games may need: take every isbios zip that exists in the collections.
extra_bios = {}
for folder in arcade:
    for base, _dirs, files in os.walk(os.path.join(ROOT, folder)):
        for name in files:
            stem = name.lower()[:-4] if name.lower().endswith(".zip") else None
            if stem and stem in bios_names and stem not in chosen and stem not in extra_bios:
                path = os.path.join(base, name)
                if os.path.getsize(path) <= 64 * 1024 * 1024:
                    extra_bios[stem] = path
print("extra bios found in collections:", len(extra_bios))

os.makedirs(STAGE, exist_ok=True)
rows = []
total = 0
for stem, (path, size, folder) in sorted(chosen.items()):
    target = os.path.join(STAGE, stem + ".zip")
    with open(path, "rb") as src, open(target, "wb") as dst:
        dst.write(src.read())
    total += size
    rows.append((stem + ".zip", folder, size))
for stem, path in list(chosen_bios) + sorted(extra_bios.items()):
    target = os.path.join(STAGE, stem + ".zip")
    if os.path.exists(target):
        continue
    with open(path, "rb") as src, open(target, "wb") as dst:
        dst.write(src.read())
    size = os.path.getsize(target)
    total += size
    rows.append((stem + ".zip", "bios", size))

with io.open(r"D:\Temp\xTemp\pid300\sample300.csv", "w", encoding="utf-8", newline="") as handle:
    handle.write("file,folder,bytes\n")
    for row in rows:
        handle.write("%s,%s,%d\n" % row)

with tarfile.open(TAR, "w") as tar:
    for name in sorted(os.listdir(STAGE)):
        tar.add(os.path.join(STAGE, name), arcname=name)

print("files in sample: %d, %.1f MB, tar %.1f MB" % (
    len(rows), total / 1048576.0, os.path.getsize(TAR) / 1048576.0))
