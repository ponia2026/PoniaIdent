// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>
#include <vector>

namespace poniaident {

// Which kind of collection a root folder is, decided by file fingerprints only.
enum class Layout { bare, pegasus, emuelec };

const char* to_string(Layout value);

// Looks for `metadata.pegasus.txt` (up to three levels down) first, then for a `gamelist.xml`
// or the bios + savestates + splash trio. Pegasus wins when both exist, because it declares
// the core per game.
Layout detect_layout(const std::string& root);

// What a first-level folder name means for identification.
enum class FolderKind {
    infrastructure,  // bios, bezels, downloads...: never a system
    arcade_dat,      // a system whose romsets a dat describes; the folder names the dat family
    arcade_open,     // "arcade": no hint about the core at all
    other_system,    // console, handheld, computer, engine: not matched against arcade dats
    unknown
};

struct FolderClass {
    FolderKind kind = FolderKind::unknown;
    std::string system;      // normalized system key, empty when unknown
    std::string dat_family;  // "fbneo" or "mame" for arcade_dat, otherwise empty
};

// Normalizes spellings (supergrafx/sgfx, odyssey/odyssey2, short names) and classifies. The
// folder name is only a weak hint: it picks the dat, it never decides the core.
FolderClass classify_folder(const std::string& folder_name);

// A launch command reduced to the core it names.
struct LaunchCore {
    std::string family;  // "fbneo", "mame", "other", or empty when nothing was declared
    std::string core;    // normalized core id: fbneo, mame2003_plus, mame2010, mamearcade, or the raw name
};
LaunchCore core_from_launch(const std::string& launch);

// One game of a Pegasus metadata file.
struct PegasusGame {
    std::string title;
    std::vector<std::string> files;  // as written, relative to the metadata file's folder
    std::string launch;              // the game's own launch, empty when it has none
    LaunchCore declared;             // game launch, else the collection's, already reduced
};

struct PegasusCollection {
    std::string name;
    std::string launch;  // the collection header's launch
    std::vector<PegasusGame> games;
};

// Reads one metadata.pegasus.txt. A game's own launch wins over the collection's.
bool read_pegasus_metadata(const std::string& path, std::vector<PegasusCollection>& out,
                           std::string& error);

}  // namespace poniaident
