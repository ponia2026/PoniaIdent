// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// The library entry points for a whole collection: survey_collection and plan_collection.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "poniaident/collection.h"

namespace fs = std::filesystem;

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
    const fs::path root = fs::temp_directory_path() / "poniaident_collection_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "Roms");
    fs::create_directories(root / "bios");
    {
        std::ofstream(root / "Roms" / "fb.zip") << "x";
        std::ofstream meta(root / "Roms" / "metadata.pegasus.txt");
        meta << "collection: P\n"
                "launch: r -L cores/fbalpha_libretro.dll {file.path}\n"
                "\n"
                "game: Declared\n"
                "file: fb.zip\n"
                "\n"
                "game: Other\n"
                "file: fb.zip\n"
                "launch: r -L cores/snes9x_libretro.dll\n"
                "\n"
                "game: Gone\n"
                "file: gone.zip\n";
    }

    poniaident::Survey survey;
    std::string err;
    check(poniaident::survey_collection(root.string(), survey, err), "survey succeeds");
    check(survey.layout == poniaident::Layout::pegasus, "layout is pegasus");
    check(survey.pegasus.games == 3 && survey.pegasus.declared == 3, "three games declare a core");
    check(survey.pegasus.by_core["fbneo"] == 2, "fbalpha counts as fbneo");
    bool bios_seen = false;
    for (const poniaident::FolderInfo& folder : survey.folders) {
        if (folder.name == "bios") {
            bios_seen = folder.klass.kind == poniaident::FolderKind::infrastructure;
        }
    }
    check(bios_seen, "bios is infrastructure");
    check(!poniaident::survey_collection((root / "nope").string(), survey, err), "missing folder fails");

    // No dat is loaded: declared games must not need one.
    poniaident::Identifier identifier;
    std::vector<poniaident::PlanEntry> entries;
    poniaident::PlanSummary summary;
    const bool planned = poniaident::plan_collection(
        root.string(), identifier,
        [&entries](const poniaident::PlanEntry& entry) {
            entries.push_back(entry);
            return true;
        },
        summary, err);
    check(planned, "plan succeeds");
    check(entries.size() == 3, "three entries");
    check(summary.declared == 2 && summary.missing == 1 && summary.dat == 0, "summary counts");
    for (const poniaident::PlanEntry& entry : entries) {
        if (entry.game == "Declared") {
            check(entry.how == poniaident::PlanHow::declared && entry.core == "fbneo" && !entry.identified,
                  "declared fbneo game keeps its core without a dat");
        }
        if (entry.game == "Gone") check(entry.how == poniaident::PlanHow::missing, "absent file is missing");
    }

    // The sink can stop the walk.
    std::size_t seen = 0;
    poniaident::plan_collection(
        root.string(), identifier,
        [&seen](const poniaident::PlanEntry&) {
            ++seen;
            return false;
        },
        summary, err);
    check(seen == 1, "sink returning false stops the walk");

    // A collection without metadata is refused.
    check(!poniaident::plan_collection((root / "bios").string(), identifier, nullptr, summary, err),
          "plan refuses a folder without metadata");

    fs::remove_all(root, ec);
    if (failures == 0) std::printf("collection_test: OK\n");
    return failures == 0 ? 0 : 1;
}
