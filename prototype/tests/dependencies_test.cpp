// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// Whether an archive's dependencies are at hand and how much they matter (dependencies.h).
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "poniaident/dependencies.h"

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
    namespace fs = std::filesystem;

    const std::vector<Dependency> deps = {{"neogeo", "bios"}, {"mslug", "parent"}, {"namcoc76", "device"}};

    // Nothing near and no L2: a missing bios is likely needed, a parent or device maybe.
    std::vector<DependencyNeed> needs = dependency_needs(deps, std::vector<std::string>(), nullptr);
    check(needs.size() == 3 && needs[0].needed == "likely" && needs[1].needed == "maybe" &&
              needs[2].needed == "maybe" && !needs[0].found,
          "missing: bios likely, parent and device maybe");

    // Found next to the archive: not needed.
    needs = dependency_needs(deps, std::vector<std::string>({"mslug", "neogeo"}), nullptr);
    check(needs[0].found && needs[0].needed == "no" && needs[1].needed == "no" && needs[2].needed == "maybe",
          "what is found is not needed");

    // L2 matched the archive as itself with nothing missing: nothing else is needed.
    Identification complete;
    Candidate best;
    best.name_match = true;
    complete.candidates.push_back(best);
    needs = dependency_needs(deps, std::vector<std::string>(), &complete);
    check(needs[0].needed == "no" && needs[2].needed == "no", "a complete archive needs nothing");

    // The default search: own folder and the folders next to it.
    std::error_code ec;
    const fs::path root = fs::temp_directory_path() / "poniaident_dependencies_test";
    fs::remove_all(root, ec);
    fs::create_directories(root / "mame");
    fs::create_directories(root / "bios");
    std::ofstream(root / "mame" / "mslug2.zip") << "x";
    std::ofstream(root / "bios" / "NeoGeo.zip") << "x";
    std::ofstream(root / "bios" / "readme.txt") << "x";
    const std::vector<std::string> nearby = archives_near((root / "mame" / "mslug2.zip").string());
    check(nearby == std::vector<std::string>({"mslug2", "neogeo"}), "archives in the folder and its neighbours");
    const std::vector<NearbyArchive> files = nearby_archives((root / "mame" / "mslug2.zip").string());
    needs = dependency_needs(deps, files, nullptr);
    check(needs[0].found && fs::path(needs[0].found_at).filename() == "NeoGeo.zip" && needs[0].needed == "no",
          "found_at names the file found in the folder next door");
    check(needs[1].found_at.empty() && !needs[1].found, "nothing found, no path");
    fs::remove_all(root, ec);

    if (failures == 0) std::printf("dependencies_test: ok\n");
    return failures == 0 ? 0 : 1;
}
