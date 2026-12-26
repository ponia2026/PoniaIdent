// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// The core fields of a Ponia metadata file (metadata.ponia.txt), as METADATA.md defines them, read
// into what resolve_core takes. The caller parses the file (Pegasus syntax) and passes the fields;
// nothing here opens a file, so it works on any storage a front end can read.
//
//   x-core          a core chosen for this game (game-level launch, gamelist <core>, a person)
//   x-core-default  the collection's or system's default core, optionally followed by its source
//   x-core-tested   this game's own runs, one per line: <core> <target> ok|fails [<date>]
//   # generator:    the second comment line names the program that wrote the file
//
// A file without a generator line was written before the fields were defined (or by hand): its
// x-core may be a declaration or a run, so it is read as a default, the weakest of the three.

#include <string>
#include <utility>
#include <vector>

#include "poniaident/declaration.h"
#include "poniaident/resolve.h"

namespace poniaident {

using MetadataFields = std::vector<std::pair<std::string, std::string>>;  // key, value (lines joined by '\n')

struct GeneratorMark {
    std::string app;      // "PoniaMDM", "PoniaEmu"
    std::string version;  // "2.1.0"
    std::string mode;     // free text after the version, "pegasus-convert"; may be empty
};

// Finds "# generator: <app> <version> [<mode>]" among the comment lines at the top of a metadata
// file's text (before the first line that is not a comment). False when there is none.
bool find_generator(const std::string& text, GeneratorMark& out);

// "# generator: <app> <version> <mode>", the line a writer puts right after the header.
std::string generator_line(const GeneratorMark& mark);

struct MetadataCores {
    bool declared = false;
    Declaration declaration;        // source "metadata-game" (pinned) or "metadata-default"
    std::vector<TestedCore> tested;  // from x-core-tested
    std::vector<std::string> problems;  // lines of x-core-tested that could not be read
};

// The core evidence of one game: its own fields first, the collection block's x-core-default when
// the game has none. `has_generator` says whether the file carries a generator line.
MetadataCores metadata_cores(const MetadataFields& collection, const MetadataFields& game, bool has_generator);

// One x-core-tested line in the form metadata_cores reads.
std::string tested_line(const TestedCore& run, const std::string& date);

}  // namespace poniaident
