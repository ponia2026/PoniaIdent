// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace poniaident {

enum class Confidence { unknown, weak, probable, certain };

const char* to_string(Confidence value);

// One rom file as described by a dat file.
struct RomDef {
    std::string name;
    std::uint64_t size = 0;
    std::uint32_t crc = 0;
    bool has_crc = false;
    std::string sha1;
};

// One game or machine as described by a dat file.
struct SetDef {
    std::string name;
    std::string parent;      // cloneof: the game this set is a clone of
    std::string romof;       // romof: the bios or parent whose roms this set borrows
    std::string sourcefile;  // MAME driver file, empty for dat files that do not carry it
    bool is_bios = false;    // a shared bios or device rom, not a playable game
    std::vector<RomDef> roms;
};

// One file inside a zip archive, as read from the central directory.
struct ZipEntry {
    std::string name;
    std::uint64_t size = 0;
    std::uint32_t crc = 0;
    bool encrypted = false;
};

struct ZipArchive {
    std::string path;
    std::uint64_t file_size = 0;
    std::vector<ZipEntry> entries;
};

struct Candidate {
    std::string set;
    std::string system;
    std::string core;
    std::string core_reason;
    double completeness = 0.0;  // matched roms / roms the set expects
    double purity = 0.0;        // archive entries that belong to this set / all entries
    double score = 0.0;         // honest match score, shown to the user
    double rank_score = 0.0;    // score plus the name and dat-order nudges used for sorting
    Confidence confidence = Confidence::unknown;
    bool name_match = false;    // set name equals the archive name
    bool bios = false;          // the match is a bios, so the archive is not a game
    std::size_t matched = 0;
    std::size_t inherited = 0;            // roms borrowed from a parent or bios zip
    std::vector<std::string> inherited_from;  // the zips that supplied them
    std::size_t identifying = 0;  // matched roms that are not shared hardware files
    std::size_t expected = 0;
    std::vector<std::string> missing;

    // Files are missing from this archive, but they are not lost: they live in another zip
    // the folder does not have. Naming that zip is what turns "21 files missing" into
    // "copy 1944.zip next to it".
    struct MissingGroup {
        std::string set;
        std::size_t count = 0;
        bool bios = false;
    };
    std::vector<MissingGroup> needs;
};

struct Identification {
    std::string path;
    std::string dat_core;  // core implied by the dat that produced the match
    std::size_t entry_count = 0;
    std::vector<Candidate> candidates;  // best first, at most three
    bool has_match() const { return !candidates.empty(); }
};

}  // namespace poniaident
