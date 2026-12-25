#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
# Copyright (c) 2026 Ponia
"""Builds the L1 dependency index: which other romsets a romset needs, from the dat alone.

usage: build_dependency_index.py <out.tsv> <dat.xml> [<dat.xml> ...] [--devices FILE]

One line per (romset, dependency): `<romset>\t<dependency>\t<kind>`, kind being

  parent  the set it is a clone of (cloneof): a split romset is complete only with its parent zip;
  bios    a shared set further up the romof chain (neogeo, pgm, naomi...);
  device  a device whose roms live in a zip of its own (namcoc76, qsound_hle...). Only devices
          listed in --devices (default: dependency_devices.txt next to this tool) that the dat
          gives dumped, non optional roms are kept: most devices with roms are never a separate
          file in a collection.

Like the platform index, this records names only, never a rom list, so it can be tracked in the
repository. Earlier dats win when two describe the same romset. Reads MAME `-listxml` output
(<machine>) and logiqx dats (<game>). FBNeo's dat is non-commercial: build its table into a file
of its own, outside the repository, for a product that may carry it.
"""
import os
import sys
import xml.etree.ElementTree as ET

KIND_ORDER = {"parent": 0, "bios": 1, "device": 2}


def read_whitelist(path):
    names = set()
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            line = line.split("#", 1)[0].strip()
            if line:
                names.add(line.lower())
    return names


def read_machines(path, machines):
    for _event, element in ET.iterparse(path, events=("end",)):
        if element.tag not in ("machine", "game"):
            continue
        name = (element.get("name") or "").lower()
        if name and name not in machines:
            roms = [r for r in element.findall("rom")
                    if r.get("status") != "nodump" and r.get("optional") != "yes"]
            machines[name] = {
                "cloneof": (element.get("cloneof") or "").lower(),
                "romof": (element.get("romof") or "").lower(),
                "isbios": element.get("isbios") == "yes",
                "isdevice": element.get("isdevice") == "yes",
                "has_roms": bool(roms),
                "devices": sorted({(d.get("name") or "").lower() for d in element.findall("device_ref")} - {""}),
            }
        element.clear()


def dependencies(name, machines, whitelist):
    entry = machines[name]
    found = []
    if entry["cloneof"] and entry["cloneof"] in machines:
        found.append((entry["cloneof"], "parent"))
    # Up the romof chain: every set other than the clone parent shares roms with this one.
    seen = {name}
    step = entry["romof"]
    while step and step in machines and step not in seen:
        seen.add(step)
        if step != entry["cloneof"]:
            found.append((step, "bios"))
        step = machines[step]["romof"]
    for device in entry["devices"]:
        target = machines.get(device)
        if device in whitelist and target and target["isdevice"] and target["has_roms"]:
            found.append((device, "device"))
    unique, seen_names = [], set()
    for dep, kind in sorted(found, key=lambda item: KIND_ORDER[item[1]]):
        if dep not in seen_names:
            seen_names.add(dep)
            unique.append((dep, kind))
    return unique


def main(argv):
    args = argv[1:]
    devices = os.path.join(os.path.dirname(os.path.abspath(__file__)), "dependency_devices.txt")
    if "--devices" in args:
        at = args.index("--devices")
        devices = args[at + 1]
        del args[at:at + 2]
    if len(args) < 2:
        print(__doc__)
        return 2
    out_path, dats = args[0], args[1:]
    whitelist = read_whitelist(devices)
    machines = {}
    for dat in dats:
        before = len(machines)
        read_machines(dat, machines)
        print("%s: +%d" % (dat, len(machines) - before), file=sys.stderr)

    lines, counts = [], {"parent": 0, "bios": 0, "device": 0}
    for name in sorted(machines):
        entry = machines[name]
        if entry["isdevice"] or entry["isbios"]:
            continue  # nobody launches a device or a bios
        for dep, kind in dependencies(name, machines, whitelist):
            lines.append("%s\t%s\t%s" % (name, dep, kind))
            counts[kind] += 1
    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        out.write("\n".join(lines) + "\n")
    print("wrote %s: %d dependencies (%s)" % (out_path, len(lines),
          ", ".join("%s %d" % (k, v) for k, v in counts.items())), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
