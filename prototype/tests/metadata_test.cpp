// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// The core fields of a Ponia metadata file (METADATA.md), read into resolve_core's input.
#include <cstdio>
#include <string>
#include <vector>

#include "poniaident/metadata.h"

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
    using namespace poniaident;

    // The generator line: among the comment lines at the top, never further down.
    GeneratorMark mark;
    const std::string file = "# Ponia metadata (Pegasus-compatible superset), one file per platform folder\n"
                             "# generator: PoniaMDM 2.1.0 pegasus-convert\r\n"
                             "collection: Arcade\n";
    check(find_generator(file, mark) && mark.app == "PoniaMDM" && mark.version == "2.1.0" &&
              mark.mode == "pegasus-convert",
          "the generator line is found");
    check(generator_line(mark) == "# generator: PoniaMDM 2.1.0 pegasus-convert", "and written back the same");
    check(!find_generator("# Ponia metadata\ncollection: x\n# generator: PoniaEmu 2.0.0\n", mark),
          "a generator line after the comment block does not count");
    check(!find_generator("collection: x\n", mark), "a file without one has none");

    const MetadataFields collection = {{"collection", "Arcade"}, {"x-core-default", "mamearcade pegasus-collection"}};

    // A game with its own core, in a file with a generator line: pinned.
    {
        const MetadataFields game = {{"game", "Batman Forever"}, {"file", "batmanfr.zip"}, {"x-core", "fbneo"}};
        const MetadataCores cores = metadata_cores(collection, game, true);
        check(cores.declared && cores.declaration.core == "fbneo" && cores.declaration.source == "metadata-game",
              "x-core is the game's own choice");
    }

    // No core of its own: the collection's default, a default.
    {
        const MetadataFields game = {{"game", "Puyo Puyo Sun"}, {"file", "puyosun.zip"}};
        const MetadataCores cores = metadata_cores(collection, game, true);
        check(cores.declared && cores.declaration.core == "mamearcade" &&
                  cores.declaration.source == "metadata-default" && cores.declaration.version_tag == "pegasus-collection",
              "x-core-default of the collection block, with its source");
    }

    // A file from before the fields were defined: its x-core is only a default.
    {
        const MetadataFields game = {{"game", "Old"}, {"file", "old.zip"}, {"x-core", "mame2003_plus"}};
        const MetadataCores cores = metadata_cores({}, game, false);
        check(cores.declared && cores.declaration.core == "mame2003_plus" &&
                  cores.declaration.source == "metadata-default",
              "without a generator line x-core is read as a default");
    }

    // This game's own runs, one per line; bad lines are reported, not guessed.
    {
        const MetadataFields game = {
            {"file", "batmanfr.zip"},
            {"x-core-tested", "mamearcade windows-x64 fails 2026-12-26\n  mame2003_plus windows-x64 ok\n"
                              "fbneo - ok\nnonsense\nmame2010 linux-arm64 maybe\n"}};
        const MetadataCores cores = metadata_cores({}, game, true);
        check(!cores.declared, "no x-core, no default: nothing declared");
        check(cores.tested.size() == 3 && cores.tested[0].core == "mamearcade" && !cores.tested[0].ok &&
                  cores.tested[0].target == "windows-x64" && cores.tested[1].ok && cores.tested[2].target.empty(),
              "every readable line is a run; '-' is no build");
        check(cores.problems.size() == 2, "unreadable lines are listed");
        check(tested_line(cores.tested[0], "2026-12-26") == "mamearcade windows-x64 fails 2026-12-26" &&
                  tested_line(cores.tested[2], "") == "fbneo - ok",
              "a run is written in the form it is read");

        // Into resolve_core: on the build they ran on, the game's own runs decide.
        const Platform stv = platform_from_sourcefile("sega/stv.cpp");
        ResolveInput in;
        in.path = "/roms/batmanfr.zip";
        in.platform = &stv;
        in.tested = cores.tested;
        in.target = Target::WindowsX64;
        const Resolution here = resolve_core(in);
        check(here.core == "mame2003_plus" && here.options.front().l3_scope == "game" && here.decided_by == Layer::L1,
              "the game's runs agree with the driver rule");
        check(here.options.back().core == "mamearcade" && here.options.back().l3 == "fails",
              "the core that failed for this game goes last");
        in.max_layer = Layer::L1;
        check(resolve_core(in).options.back().l3.empty(), "the game's runs are L3: not read below it");

        // On another build they are a hint: never high, and they say where they come from.
        in.max_layer = Layer::L3;
        in.target = Target::AndroidV8a;
        const Resolution there = resolve_core(in);
        bool seen = false;
        for (const ResolvedCore& row : there.options) {
            if (row.core != "mame2003_plus") continue;
            seen = row.l3 == "medium" && row.l3_other_target &&
                   row.l3_targets == std::vector<std::string>({"windows-x64"});
        }
        check(seen, "another build's runs are a medium hint naming the build");
        bool fbneo_here = false;
        for (const ResolvedCore& row : there.options) {
            if (row.core == "fbneo") fbneo_here = row.l3 == "high" && !row.l3_other_target;
        }
        check(fbneo_here, "a run naming no build counts on every build");
    }

    if (failures == 0) std::printf("metadata_test: ok\n");
    return failures == 0 ? 0 : 1;
}
