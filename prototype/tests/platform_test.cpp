// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// L1: romset name -> driver file -> platform and bucket.
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "poniaident/platform.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    using poniaident::Platform;
    using poniaident::PlatformIndex;

    check(poniaident::romset_name("C:\\roms\\SF2CE.ZIP") == "sf2ce", "romset name: folders, case and .zip");
    check(poniaident::romset_name("/a/b/kof98.7z") == "kof98", "romset name: .7z");
    check(poniaident::romset_name("plain") == "plain", "romset name: bare");

    PlatformIndex index;
    const std::size_t added = index.load_text(
        "# comment\n"
        "sf2ce\tcapcom/cps1.cpp\n"
        "sf2ceb\tcapcom/cps1bl_5205.cpp\n"
        "ddtod\tcapcom/cps1.cpp\r\n"
        "1944\tcapcom/cps2.cpp\n"
        "jojo\tcapcom/cps3.cpp\n"
        "kof98\tsnk/neogeo.cpp\n"
        "kof97cd\tsnk/neogeocd.cpp\n"
        "ddp3\tigs/pgm.cpp\n"
        "orleg2\tigs/pgm2.cpp\n"
        "pacman\tpacman/pacman.cpp\n"
        "batmanfr\tsega/stv.cpp\n"
        "oddgame\tmisc/odd.cpp\n"
        "z80\tdevices/cpu/z80/z80.cpp\n"
        "kof98\tsomething/else.cpp\n"
        "no_tab_line\n");
    check(added == 13, "load_text counts new entries only");
    check(index.size() == 13, "duplicate romset keeps the first entry");
    check(!index.add("kof98", "x/y.cpp"), "add refuses a romset already present");
    check(!index.add("", "x/y.cpp"), "add refuses an empty name");

    Platform a = index.classify("D:\\x\\SF2CE.zip");
    check(a.known && a.bucket == "cps1" && a.platform == "capcom/cps1", "cps1 game");
    check(index.classify("sf2ceb").bucket == "cps1", "cps1 bootleg board shares the cps1 bucket");
    check(index.classify("1944").bucket == "cps2", "cps2 game");
    check(index.classify("jojo").bucket == "cps3", "cps3 game");
    check(index.classify("kof98").bucket == "neogeo", "first entry wins for a duplicate");
    check(index.classify("kof98").platform == "snk/neogeo", "neogeo platform");
    check(index.classify("kof97cd").bucket == "arcade", "neogeo cd is not the neogeo bucket");
    check(index.classify("ddp3").bucket == "pgm", "pgm bucket");
    check(index.classify("orleg2").bucket == "pgm2", "pgm2 bucket");
    check(index.classify("pacman").bucket == "arcade", "other driver is plain arcade");
    check(index.classify("oddgame").coarse, "misc driver is marked coarse");
    check(!index.classify("pacman").coarse, "specific driver is not coarse");

    // Devices are not games: their own bucket, coarse, and nothing to run.
    const Platform& device = index.classify("z80");
    check(device.known && device.bucket == "device" && device.coarse && device.cores.empty(), "device definition");

    // Hardware family uses the L2 vocabulary; cores follow the bucket rules.
    check(index.classify("1944").system == "cps2", "system uses the hardware family name");
    check(index.classify("kof98").system == "neogeo", "neogeo family");
    check(index.classify("pacman").system == "pacman", "family falls back to the driver stem");
    using Cores = std::vector<std::string>;
    check(index.classify("1944").cores == Cores({"fbneo", "mame2003_plus", "mame2010", "mamearcade"}),
          "cps2 tries fbneo first and keeps full MAME last");
    check(index.classify("kof98").cores == index.classify("1944").cores, "neogeo shares the fbneo first order");
    check(index.classify("pacman").cores == Cores({"mamearcade", "fbneo", "mame2003_plus", "mame2010"}),
          "plain arcade starts with full MAME");
    check(!index.classify("pacman").core_rule, "the general order is not a driver rule");
    check(index.classify("jojo").cores == Cores({"fbneo", "mame2010", "mamearcade"}), "cps3 skips mame2003_plus");
    check(index.classify("orleg2").cores == Cores({"mamearcade"}), "pgm2 needs full MAME");
    check(index.classify("batmanfr").cores == Cores({"mame2003_plus", "mamearcade", "fbneo", "mame2010"}),
          "ST-V starts with the year-versioned MAME core");
    check(index.classify("batmanfr").core_rule && index.classify("batmanfr").bucket == "arcade",
          "ST-V order comes from a driver rule");
    check(index.classify("nosuchgame").cores.empty(), "unknown has no core");

    const Platform missing = index.classify("nosuchgame.zip");
    check(!missing.known && missing.bucket == "unknown", "unindexed romset is unknown");
    check(!poniaident::platform_from_sourcefile("").known, "empty source file is unknown");
    check(poniaident::platform_from_sourcefile("simple.cpp").platform == "simple", "driver without folder");

    // The binary form answers exactly like the text form.
    const std::string blob = index.to_binary();
    check(blob.size() > 24 && blob.compare(0, 4, "PIDX") == 0, "binary starts with the magic");
    PlatformIndex packed;
    std::string error;
    check(packed.load_binary_memory(blob.data(), blob.size(), error), "binary loads");
    check(packed.size() == index.size(), "binary keeps every romset");
    for (const char* name : {"sf2ce", "sf2ceb", "ddtod", "1944", "jojo", "kof98", "kof97cd", "ddp3", "orleg2", "pacman",
                             "batmanfr", "oddgame", "z80", "nosuchgame", "", "SF2CE.ZIP", "C:\\r\\KOF98.7z"}) {
        const Platform& want = index.classify(name);
        const Platform& got = packed.classify(name);
        check(want.known == got.known && want.bucket == got.bucket && want.platform == got.platform &&
                  want.sourcefile == got.sourcefile && want.coarse == got.coarse && want.system == got.system &&
                  want.cores == got.cores,
              name);
    }
    check(packed.to_binary() == blob, "binary survives a second round trip unchanged");
    check(!packed.add("newgame", "x/y.cpp") && !packed.classify("sf2ce").bucket.empty() && packed.size() == index.size(),
          "add on a binary index is refused and leaves the index intact");

    // Swapping two offsets keeps every record in bounds but breaks the order: refused.
    {
        const auto u32 = [&](std::size_t at) {
            return static_cast<std::uint32_t>(static_cast<unsigned char>(blob[at])) |
                   (static_cast<std::uint32_t>(static_cast<unsigned char>(blob[at + 1])) << 8) |
                   (static_cast<std::uint32_t>(static_cast<unsigned char>(blob[at + 2])) << 16) |
                   (static_cast<std::uint32_t>(static_cast<unsigned char>(blob[at + 3])) << 24);
        };
        const std::size_t offsets_at = 24 + u32(16);
        std::string unsorted = blob;
        for (int b = 0; b < 4; ++b) std::swap(unsorted[offsets_at + b], unsorted[offsets_at + 4 + b]);
        PlatformIndex probe;
        check(!probe.load_binary_memory(unsorted.data(), unsorted.size(), error), "out of order names are refused");
    }

    // A damaged file is refused as a whole and leaves nothing behind.
    const std::string cut = blob.substr(0, blob.size() - 3);
    check(!packed.load_binary_memory(cut.data(), cut.size(), error), "truncated binary is refused");
    check(packed.size() == 0 && !packed.classify("sf2ce").known, "a refused load leaves the index empty");
    std::string bad = blob;
    bad[0] = 'X';
    check(!packed.load_binary_memory(bad.data(), bad.size(), error), "wrong magic is refused");
    std::string broken = blob;
    // The last record (z80, no dependency) ends with its driver id and a dependency count of 0.
    broken[broken.size() - 2] = static_cast<char>(0x7F);  // a driver that does not exist
    broken[broken.size() - 3] = static_cast<char>(0x7F);
    check(!packed.load_binary_memory(broken.data(), broken.size(), error), "a record with a bad driver id is refused");

    // ---- dependencies ----
    PlatformIndex deps;
    deps.load_text(
        "primglex\tnamco/namcos11.cpp\n"
        "namcoc76\tnamco/namcoc7x.cpp\n"
        "mslug\tsnk/neogeo.cpp\n"
        "neogeo\tsnk/neogeo.cpp\n"
        "wof\tcapcom/cps1.cpp\n"
        "wofa\tcapcom/cps1.cpp\n"
        "qsound_hle\tdevices/sound/qsoundhle.cpp\n"
        "gticlub\tkonami/gticlub.cpp\n");
    const std::size_t dep_lines = deps.load_dependencies_text(
        "# romset dependency kind\n"
        "primglex\tnamcoc76\tdevice\n"
        "mslug\tneogeo\tbios\n"
        "wofa\tqsound_hle\tdevice\n"
        "wofa\twof\tparent\n"
        "wofa\twof\tparent\n"          // repeated: kept once
        "mslug\tnosuchset\tbios\n"     // points outside the index: kept as text, dropped from a .pidx
        "mslug\tmslug\tparent\n"       // a set never depends on itself
        "gticlub\tx\tbadkind\n");      // unknown kind: skipped
    check(dep_lines == 5 && deps.dependency_count() == 5, "dependency lines are read, bad ones skipped");

    const auto names_of = [](const std::vector<poniaident::Dependency>& list) {
        std::string out;
        for (const auto& d : list) out += (out.empty() ? "" : ",") + d.name + ":" + d.kind;
        return out;
    };
    check(names_of(deps.dependencies("/storage/x/MAME SPO/primglex.zip")) == "namcoc76:device",
          "primglex needs namcoc76, from a path");
    check(names_of(deps.dependencies("wofa")) == "wof:parent,qsound_hle:device", "parents come before devices");
    check(deps.dependencies("gticlub").empty(), "a set that stands alone has no dependency");
    check(deps.dependencies("unknown").empty(), "an unknown set has no dependency");

    const std::string deps_blob = deps.to_binary();
    PlatformIndex deps_packed;
    check(deps_packed.load_binary_memory(deps_blob.data(), deps_blob.size(), error), "an index with dependencies packs");
    check(deps_packed.dependency_count() == 4, "a dependency on a set outside the index is not packed");
    check(names_of(deps_packed.dependencies("wofa")) == "wof:parent,qsound_hle:device", "packed dependencies keep their order");
    check(names_of(deps_packed.dependencies("mslug")) == "neogeo:bios", "packed bios dependency");
    check(deps_packed.classify("primglex").platform == "namco/namcos11", "classify still works on version 2");
    check(deps_packed.to_binary() == deps_blob, "a version 2 index survives a second round trip");
    check(deps_packed.load_dependencies_text("gticlub\tneogeo\tbios\n") == 1 &&
              names_of(deps_packed.dependencies("gticlub")) == "neogeo:bios",
          "text dependencies can be added on top of a binary index");

    // A dependency pointing past the last record is refused: find primglex's record (one dependency).
    {
        const std::string needle = std::string("\x08") + "primglex";
        const std::size_t at = deps_blob.find(needle);
        check(at != std::string::npos, "the primglex record is in the binary");
        std::string bad_dep = deps_blob;
        const std::size_t index_at = at + needle.size() + 2 + 1 + 1;  // driver id, count, kind
        for (int b = 0; b < 4; ++b) bad_dep[index_at + b] = static_cast<char>(0x7F);
        PlatformIndex probe;
        check(!probe.load_binary_memory(bad_dep.data(), bad_dep.size(), error), "a dependency pointing nowhere is refused");
    }

    // A version 1 file (records without dependencies) is still read.
    {
        const auto put32 = [](std::string& s, std::uint32_t v) {
            for (int b = 0; b < 4; ++b) s += static_cast<char>((v >> (8 * b)) & 0xFF);
        };
        std::string drivers;
        drivers += static_cast<char>(15);
        drivers += '\0';
        drivers += "capcom/cps2.cpp";
        std::string names, offsets;
        for (const char* name : {"1944", "ddtod"}) {
            put32(offsets, static_cast<std::uint32_t>(names.size()));
            names += static_cast<char>(std::string(name).size());
            names += name;
            names += std::string("\0\0", 2);  // driver 0
        }
        std::string v1("PIDX", 4);
        put32(v1, 1);
        put32(v1, 1);
        put32(v1, 2);
        put32(v1, static_cast<std::uint32_t>(drivers.size()));
        put32(v1, static_cast<std::uint32_t>(names.size()));
        v1 += drivers + offsets + names;
        PlatformIndex old;
        check(old.load_binary_memory(v1.data(), v1.size(), error), "a version 1 index loads");
        check(old.classify("ddtod").bucket == "cps2" && old.dependencies("ddtod").empty(), "version 1 answers, no dependencies");
    }

    if (failures == 0) std::printf("platform_test: ok\n");
    return failures == 0 ? 0 : 1;
}
