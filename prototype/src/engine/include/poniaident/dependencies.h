// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// Whether the romsets an archive depends on are at hand, and how much that matters. The list of
// dependencies comes from the L1 index (PlatformIndex::dependencies); where to look for them is the
// front end's business, so the search below is only the default the command line tool uses.

#include <string>
#include <vector>

#include "poniaident/identify.h"
#include "poniaident/platform.h"

namespace poniaident {

struct DependencyNeed {
    std::string name;    // the other romset
    std::string kind;    // parent, bios, device (see Dependency)
    bool found = false;  // a .zip / .7z of that name is among the archives looked at
    // no      found; or L2 matched the archive under its own name with nothing missing
    // likely  a bios that is nowhere: games without their bios do not start
    // maybe   a parent or device that is nowhere: most collections hold merged romsets that
    //         carry those files, so this only matters when the game does not start
    std::string needed;
    std::string found_at;  // the file that was found (as listed), empty when none was
};

struct NearbyArchive {
    std::string name;  // romset name: lower case, no extension
    std::string path;  // the file
};

// `nearby`: romset names (lower case, no extension) of the archives a front end would load
// alongside, sorted. `identification` is the L2 answer for the archive, or null without L2.
std::vector<DependencyNeed> dependency_needs(const std::vector<Dependency>& deps,
                                             const std::vector<std::string>& nearby,
                                             const Identification* identification);

// The same with the files themselves, sorted by name (nearby_archives): `found_at` names the file.
std::vector<DependencyNeed> dependency_needs(const std::vector<Dependency>& deps,
                                             const std::vector<NearbyArchive>& nearby,
                                             const Identification* identification);

// The default place to look: the archive's own folder and every folder next to it (the other
// folders under the same parent), .zip and .7z files only, sorted by name. When two folders hold a
// zip of the same name, the one in the archive's own folder comes first.
std::vector<NearbyArchive> nearby_archives(const std::string& archive);

// The names alone (no duplicates), for the first dependency_needs.
std::vector<std::string> archives_near(const std::string& archive);

}  // namespace poniaident
