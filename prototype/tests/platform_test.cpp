// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// L1: romset name -> driver file -> platform and bucket.
#include <cstdio>
#include <string>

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
        "kof98\tsomething/else.cpp\n"
        "no_tab_line\n");
    check(added == 11, "load_text counts new entries only");
    check(index.size() == 11, "duplicate romset keeps the first entry");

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
                             "oddgame", "nosuchgame", "", "SF2CE.ZIP", "C:\\r\\KOF98.7z"}) {
        const Platform& want = index.classify(name);
        const Platform& got = packed.classify(name);
        check(want.known == got.known && want.bucket == got.bucket && want.platform == got.platform &&
                  want.sourcefile == got.sourcefile && want.coarse == got.coarse,
              name);
    }
    check(packed.to_binary() == blob, "binary survives a second round trip unchanged");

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
