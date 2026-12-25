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
        "oddgame\tmisc/odd.cpp\n"
        "z80\tdevices/cpu/z80/z80.cpp\n"
        "kof98\tsomething/else.cpp\n"
        "no_tab_line\n");
    check(added == 12, "load_text counts new entries only");
    check(index.size() == 12, "duplicate romset keeps the first entry");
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
    const std::vector<std::string> fb_first = {"fbneo", "mame2003_plus", "mame2010"};
    check(index.classify("1944").cores == fb_first, "cps2 tries fbneo first");
    check(index.classify("pacman").cores == fb_first, "plain arcade uses the general order");
    check(index.classify("jojo").cores == std::vector<std::string>({"fbneo", "mame2010"}), "cps3 skips mame2003_plus");
    check(index.classify("orleg2").cores == std::vector<std::string>({"mamearcade"}), "pgm2 needs full MAME");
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
                             "oddgame", "z80", "nosuchgame", "", "SF2CE.ZIP", "C:\\r\\KOF98.7z"}) {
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
    broken[broken.size() - 1] = static_cast<char>(0x7F);  // the last record names a driver that does not exist
    broken[broken.size() - 2] = static_cast<char>(0x7F);
    check(!packed.load_binary_memory(broken.data(), broken.size(), error), "a record with a bad driver id is refused");

    if (failures == 0) std::printf("platform_test: ok\n");
    return failures == 0 ? 0 : 1;
}
