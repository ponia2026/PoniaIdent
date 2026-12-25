// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// L3, real runs: whether a romset with a given content actually loads on a given core. The
// engine does not run cores; it names the content (the hashes below, the key a sampler reports
// under) and reads the published aggregate of what samplers reported (l3_results.tsv).

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// ---- Content keys ----------------------------------------------------------------------------
//
// Both hashes take a list of crc32 values, sort them ascending, write each as 8 lowercase hex
// digits with no separator, take the SHA-256 of that text and keep its first 16 hex digits.
// Repeated values are kept (a set may list the same file twice). The algorithm name travels
// with every hash, so a later change of the recipe can never be mixed with this one.

// The set as a dat defines it: every rom of the set that has a crc (nodump roms have none and
// are left out), including the roms it shares with its parent or bios, because a MAME dat
// lists those under the set too. Independent of how the user's zips are packed.
constexpr const char* kSetHashAlgo = "crc32-sorted-sha256-16@1";

// What an archive holds: the crc of every file entry of the zip that counts_in_archive_hash()
// keeps. Use it when L2 did not match a set completely, so there is no dat definition the
// content is known to equal.
constexpr const char* kArchiveHashAlgo = "crc32-archive-sorted-sha256-16@1";

std::string crc_list_hash(std::vector<std::uint32_t> crcs);

// Whether a zip entry is part of the archive's content key. Left out: folders, empty files, and
// text side files (.txt .nfo .md .dat .xml .json .ini .cfg, any case) that collections add or
// drop without touching the roms. The list is part of kArchiveHashAlgo: changing it needs a new
// algorithm name.
bool counts_in_archive_hash(const std::string& entry_name, std::uint64_t size);

// Lowercase hex SHA-256 of `data` (64 characters).
std::string sha256_hex(const std::string& data);

// ---- Published aggregate ---------------------------------------------------------------------

struct L3Verdict {
    std::string verdict;      // high | medium | fails (see l3_aggregate.py for the thresholds)
    unsigned users = 0;       // distinct people behind the answer (the main threshold)
    unsigned installs = 0;    // distinct installs (machines) behind the answer
    double ok_ratio = 0.0;    // per person: each user's own share of "ok" runs, averaged over users
    // "exact": this content on this core. "rollup": any content version of this set on this core,
    // the fallback once a dat update changed the content key; never better than medium.
    std::string scope;
};

// The published results, read by column name (their order and extra columns do not matter;
// '#' lines are skipped). The engine recomputes every verdict from ok_ratio, so the file's own
// verdict column is never trusted.
//
// l3_results.tsv, the exact results, one line per (romset, crc_set_hash, hash_algo, core), with
// at least: romset crc_set_hash hash_algo core users installs ok_ratio trusted. `trusted` is 1
// when some sampler behind the line could read its core binary; an untrusted line is never high.
// A file of the older layout, with a core_hash column instead of trusted, is read too: an empty
// core_hash counts as untrusted.
//
// Several lines for one key (the older layout keeps one per core binary) are combined: users and
// installs take the largest line (the same person or machine can be behind several binaries, so
// adding would count them twice), and ok_ratio is weighted by each line's users, the unit it was
// computed in. The hash algorithm is part of the key, so results of two recipes never meet.
//
// l3_results_rollup.tsv, one line per (romset, core) over every content version, with at least:
// romset core users installs ok_ratio trusted contents. It is a separate file because what a line
// may claim depends on which file it came from: a rollup answer is never better than medium.
class L3Results {
public:
    bool load_tsv(const std::string& path, std::string& error);
    std::size_t load_text(const std::string& text);  // rows read; adds to what is loaded
    bool load_rollup_tsv(const std::string& path, std::string& error);
    std::size_t load_rollup_text(const std::string& text);
    std::size_t size() const { return rows_; }
    std::size_t rollup_size() const { return rollup_rows_; }
    bool empty() const { return rows_ == 0 && rollup_rows_ == 0; }

    // False when nothing was reported for this content on this core.
    bool find(const std::string& romset, const std::string& hash_algo, const std::string& hash,
              const std::string& core, L3Verdict& out) const;
    // False when nothing was reported for any version of this set on this core.
    bool find_rollup(const std::string& romset, const std::string& core, L3Verdict& out) const;

private:
    struct Sum {
        double ok_weight = 0.0;   // sum of ok_ratio * users
        unsigned weight = 0;      // sum of users over the lines
        unsigned users = 0;       // largest line
        unsigned installs = 0;    // largest line
        bool trusted = false;     // some line comes from a readable core binary
    };
    static void add_line(Sum& sum, unsigned users, unsigned installs, double ok_ratio, bool trusted);
    static void fill(const Sum& sum, const char* scope, L3Verdict& out);

    std::unordered_map<std::string, Sum> sums_;    // key: romset \t hash_algo \t hash \t core
    std::unordered_map<std::string, Sum> rollup_;  // key: romset \t core
    std::size_t rows_ = 0;
    std::size_t rollup_rows_ = 0;
};

// The verdict a combined row gets, by the same thresholds the aggregator publishes with:
// ok_ratio >= 0.90 is "high", >= 0.50 "medium", below that "fails". Rows under the people and
// install thresholds are never published, so no threshold on them is applied here.
std::string l3_verdict_for(double ok_ratio);

// The content key an L3 report for this archive belongs under, always named after the set the
// archive was identified as (never after its file name). A complete (certain) match is keyed by
// the set as its dat defines it; a partial one by what the archive holds. Empty (no `hash`, no
// report) when nothing was identified, the answer is a bios or a name relation only, the set
// name is not a plain lowercase name, or the archive holds no file that counts.
struct L3Key {
    std::string romset;
    std::string hash_algo;
    std::string hash;
};
L3Key l3_key_for(const Identification& result);

// Fills every core option's l3_verdict / l3_users / l3_installs / l3_scope from `results` (the
// exact line first, the rollup line when there is none), and moves options reported to fail on
// that core ("fails") behind the others, with the note l3_fails_on_core (exact) or
// l3_fails_on_core_rollup (an older content version). A dat match says the files are right; a
// failing run says this core still does not start them, which is the better reason to try
// another core first. Calling it twice on the same answer changes nothing the second time.
void apply_l3(Identification& result, const L3Results& results);

}  // namespace poniaident
