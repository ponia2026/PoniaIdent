// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// L0, front end declaration: which core the front end itself says a ROM should run with. Cheap
// (folder names and small text files, no archive is opened) and only as good as the front end's
// own statement, so every answer carries where it came from and how far it can be trusted.
//
//   Pegasus   the collection or the game names a launch command: confidence "high".
//   EmuELEC   the drive has no definition file, only folder names. The folder set is matched
//             against the system lists of every release; the best release gives a candidate set
//             and a nominal default: confidence "medium" (one release fits) or "low" (several do).
//             A per-game <core> in a gamelist.xml is a direct statement and is "high".

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace poniaident {

struct Declaration {
    std::string system;   // Pegasus: the collection; EmuELEC: the system folder
    std::string game;     // empty = the whole system; else the game (path relative to the root)
    std::string core;     // the declared core, empty when the declaration only offers candidates
    std::vector<std::string> candidates;  // libretro cores the system may run, nominal default first
    std::string source;      // pegasus-game | pegasus-collection | gamelist | upstream@<tag> | folder-only
    std::string confidence;  // high | medium | low
    std::string version_tag; // EmuELEC release the folder set matched, otherwise empty
    // The system's definition lists a standalone emulator first while marking a libretro core as
    // the default (or the reverse), so "the default" has two readings and no single answer is given.
    bool ambiguous = false;
};

// ---- Pegasus ---------------------------------------------------------------------------------

struct PegasusDeclareSummary {
    std::size_t games = 0;       // game entries read
    std::size_t declared = 0;    // entries that name a core
    std::size_t undeclared = 0;  // entries with no launch at either level
    std::size_t unreadable = 0;  // metadata files found but not read
    bool complete = true;        // false when the folder walk stopped before the end
    std::vector<std::string> problems;  // one line per unreadable file or interrupted walk
};

// One Declaration per game file that names a launch core (the game's own launch wins over the
// collection's). False (with `error`) when `root` holds no readable metadata.pegasus.txt. A true
// result can still be partial: check `summary.complete` and `summary.problems`.
bool declare_pegasus(const std::string& root, std::vector<Declaration>& out, PegasusDeclareSummary& summary,
                     std::string& error);

// ---- EmuELEC ---------------------------------------------------------------------------------

// The system definitions of every known EmuELEC release (see tools/build_emuelec_table.py).
class EmuelecTable {
public:
    bool load_tsv(const std::string& path, std::string& error);
    std::size_t load_text(const std::string& text);  // returns rows read

    struct CoreRow {
        int emulator_index = 0;
        std::string emulator;
        bool libretro = false;
        std::string core;
        bool is_default = false;
    };
    struct System {
        std::vector<CoreRow> cores;
    };

    std::vector<std::string> tags() const { return tag_order_; }
    // Systems of one release, keyed by system name; null for an unknown tag.
    const std::vector<std::pair<std::string, System>>* release(const std::string& tag) const;
    bool empty() const { return releases_.empty(); }

private:
    std::vector<std::string> tag_order_;  // file order, oldest first
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, System>>>> releases_;
};

struct VersionScore {
    std::string tag;
    std::size_t missing = 0;  // known system folders on the drive that this release has no such system for
    std::size_t extra = 0;    // systems of this release that the drive has no folder for
};

struct EmuelecResult {
    std::vector<VersionScore> ranking;      // best first
    std::string version_tag;                // best release; empty when no folder is a known system
    std::vector<std::string> tied_tags;     // releases that score exactly like the best one (includes it)
    std::string confidence = "low";         // medium when one release fits best, low when several tie
    std::vector<std::string> ignored;       // folders that are no system of any release
    std::vector<Declaration> declarations;  // one per known system folder, plus gamelist overrides
    std::vector<std::string> problems;      // files that exist but could not be read
};

// Matches the first-level folder names of `root` against the table. A folder counts only if some
// release has a system of that name; the best release is the one with the fewest drive folders it
// cannot explain, then the fewest systems it expects that the drive lacks.
bool declare_emuelec(const std::string& root, const EmuelecTable& table, EmuelecResult& out, std::string& error);

// The same ranking from folder names alone (no file system), for tests and front ends that
// already hold the folder list.
EmuelecResult rank_emuelec(const std::vector<std::string>& folder_names, const EmuelecTable& table);

// The text of an XML element as written in a gamelist.xml, decoded: the five named entities
// (&amp; &lt; &gt; &quot; &apos;), numeric references (&#38; &#x26;) and CDATA sections. Anything
// else is kept as written. A front end that reads gamelist paths itself decodes them the same way.
std::string xml_text(const std::string& text);

}  // namespace poniaident
