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

// A new value for x-core-tested: `current` (the field as it is, lines joined by '\n') with `runs`
// written in. A run replaces the lines of the same core on the same build (the latest run is the
// one that counts there); every other line, readable or not, is kept as written. `date` goes on
// each new line (YYYY-MM-DD, or empty).
std::string merge_tested(const std::string& current, const std::vector<TestedCore>& runs, const std::string& date);

// ---- Reading a whole file --------------------------------------------------------------------

struct MetadataGame {
    MetadataFields fields;           // every key of the game block, x- keys included
    std::vector<std::string> files;  // file / files, as written (relative to the file's folder)
    std::size_t collection = 0;      // index into MetadataFile::collections
};

struct MetadataFile {
    bool has_generator = false;
    GeneratorMark generator;
    std::vector<MetadataFields> collections;  // one per collection block (at least one when games exist)
    std::vector<MetadataGame> games;
};

// Parses the text of a metadata.ponia.txt (or metadata.pegasus.txt): Pegasus syntax, keys lower
// case, continuation lines joined by '\n', a leading "- " of a file list dropped.
void read_metadata(const std::string& text, MetadataFile& out);

// Whether the program `app` may rewrite the file entirely (METADATA.md, section 2): only when its
// generator line names that program. Otherwise it may only change x-core-tested and x-core.
bool may_rewrite(const MetadataFile& file, const std::string& app);

// The core evidence of every game of a parsed file, one entry per game in file order.
std::vector<MetadataCores> metadata_cores(const MetadataFile& file);

}  // namespace poniaident
