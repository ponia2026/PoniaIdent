"""Adds the ancestor zips (cloneof / romof chain) of every sampled set to the sample folder.

A clone or hack set only carries the files that differ, so measuring a folder that has the
clone but not its parent measures the sampler, not the engine.
"""

import io
import os
import re
import sys
import tarfile

ROOT = r"D:\Temp\Pegasus G\安卓临时文件夹\Roms"
STAGE = r"D:\Temp\xTemp\pid300\parents"
CSV = r"D:\Temp\xTemp\pid300\sample300.csv"
DATS = [r"D:\Temp\xTemp\pid300\FBNeo_-_Arcade.dat",
        r"D:\Temp\xTemp\pid300\mame2010.xml"]

game_re = re.compile(r'<game\b([^>]*)>')

def attrs(chunk):
    return dict(re.findall(r'(\w+)="([^"]*)"', chunk))

parents = {}
for dat in DATS:
    with io.open(dat, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            m = game_re.search(line)
            if not m:
                continue
            a = attrs(m.group(1))
            name = (a.get("name") or "").lower()
            if not name:
                continue
            parent = (a.get("cloneof") or a.get("romof") or "").lower()
            if parent:
                parents.setdefault(name, set()).add(parent)

print("sets with a parent:", len(parents))

sampled = []
with io.open(CSV, encoding="utf-8") as handle:
    next(handle)
    for line in handle:
        sampled.append(line.split(",")[0].lower()[:-4])

# Where every zip of the collection lives, keyed by lower case stem.
index = {}
for folder in os.listdir(ROOT):
    path = os.path.join(ROOT, folder)
    if not os.path.isdir(path):
        continue
    for base, _dirs, files in os.walk(path):
        for name in files:
            if name.lower().endswith(".zip"):
                index.setdefault(name.lower()[:-4], os.path.join(base, name))

seen = set(sampled)
queue = list(sampled)
wanted = []
while queue:
    current = queue.pop()
    for parent in parents.get(current, ()):
        if parent in seen:
            continue
        seen.add(parent)
        queue.append(parent)
        if parent in index:
            wanted.append(parent)

print("ancestors missing from the collection:", len(seen) - len(sampled) - len(wanted))
os.makedirs(STAGE, exist_ok=True)
total = 0
for stem in sorted(wanted):
    source = index[stem]
    size = os.path.getsize(source)
    if size > 64 * 1024 * 1024:
        continue
    target = os.path.join(STAGE, stem + ".zip")
    with open(source, "rb") as src, open(target, "wb") as dst:
        dst.write(src.read())
    total += size

files = sorted(os.listdir(STAGE))
print("adding %d ancestor zips, %.1f MB" % (len(files), total / 1048576.0))
with tarfile.open(r"D:\Temp\xTemp\pid300\parents.tar", "w") as tar:
    for name in files:
        tar.add(os.path.join(STAGE, name), arcname=name)
