// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// L3, real runs: whether a romset with a given content actually loads on a given core. The
// engine does not run cores; it names the content (the hashes below, the key a run is recorded
// under) and reads the results of real runs kept in this repository (dat/l3/l3_results.tsv).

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

// ---- Results of real runs --------------------------------------------------------------------

struct L3Verdict {
    std::string verdict;  // high | medium | fails, from the counts (l3_verdict_for)
    unsigned ok = 0;      // runs that started and ran
    unsigned fails = 0;   // runs that did not
    // "exact": this content on this core. "rollup": any content version of this set on this core,
    // the fallback once a dat update changed the content key; never better than medium.
    std::string scope;
    // The builds the counts come from ("android-v8a"), sorted; lines that name none are not listed.
    std::vector<std::string> targets;
    // A build was asked for and none of the runs were on it: what runs on one build does not
    // always run on another (other core builds), so such an answer is never better than medium.
    bool other_target = false;
};

// The results file, dat/l3/l3_results.tsv, read by column name (order and extra columns do not
// matter; '#' lines are skipped). One line per run batch of a content on a core, with at least:
//
//   romset hash_algo hash core ok fails
//
// and target (the build the runs were on), core_build, last_run and source (the batch the runs
// came from). Lines with the same (romset, hash_algo, hash, core) add up per target; a line with
// no target counts for every target. Asked for a target, find answers from that target's runs
// when there are any, and from all runs otherwise (other_target, capped at medium); asked for
// none, from all runs. The hash algorithm is part of
// the key, so results of two recipes never meet. The rollup (any content version of a set on a
// core) is built from the same lines; there is no file of its own.
class L3Results {
public:
    bool load_tsv(const std::string& path, std::string& error);
    std::size_t load_text(const std::string& text);  // lines read; adds to what is loaded
    std::size_t size() const { return rows_; }
    bool empty() const { return rows_ == 0; }

    // False when no run was recorded for this content on this core. `target` is a build name as
    // target_name() spells it, or empty for any build.
    bool find(const std::string& romset, const std::string& hash_algo, const std::string& hash,
              const std::string& core, L3Verdict& out, const std::string& target = std::string()) const;
    // False when no run was recorded for any version of this set on this core.
    bool find_rollup(const std::string& romset, const std::string& core, L3Verdict& out,
                     const std::string& target = std::string()) const;

private:
    struct Counts {
        unsigned ok = 0;
        unsigned fails = 0;
    };
    struct Sum {
        std::vector<std::pair<std::string, Counts>> by_target;  // in the order first seen
        void add(const std::string& target, unsigned ok, unsigned fails);
    };
    static void fill(const Sum& sum, const char* scope, const std::string& target, L3Verdict& out);

    std::unordered_map<std::string, Sum> sums_;    // key: romset \t hash_algo \t hash \t core
    std::unordered_map<std::string, Sum> rollup_;  // key: romset \t core
    std::size_t rows_ = 0;
};

// Every run started: "high". Some did, some did not: "medium". None did: "fails". A single run
// counts: every line comes from runs this project made itself, so there is no threshold.
std::string l3_verdict_for(unsigned ok, unsigned fails);

// The content key a run of this archive is recorded under, always named after the set the
// archive was identified as (never after its file name). A complete (certain) match is keyed by
// the set as its dat defines it; a partial one by what the archive holds. Empty (no `hash`, not
// recorded) when nothing was identified, the answer is a bios or a name relation only, the set
// name is not a plain lowercase name, or the archive holds no file that counts.
struct L3Key {
    std::string romset;
    std::string hash_algo;
    std::string hash;
};
L3Key l3_key_for(const Identification& result);

// The runs of exactly this content on `core`: under the key l3_key_for gives, else under the
// archive's own content (kArchiveHashAlgo, the same file byte for byte), which a program may have
// recorded instead (a set whose dat may not be published, an archive that was partial then). Both
// are this content's own runs, so either answers with scope "exact".
bool find_exact(const L3Results& results, const Identification& result, const L3Key& key, const std::string& core,
                L3Verdict& out, const std::string& target = std::string());

// Fills every core option's l3_verdict / l3_ok / l3_fails / l3_scope from `results` (the exact
// content first, the rollup when there is none). A core every run started on ("high") goes first
// (note l3_proven_on_core), a core no run started on ("fails") goes behind the others (note
// l3_fails_on_core, or l3_fails_on_core_rollup for an older content version). A dat match says
// the files are right; a run says whether the core starts them. Calling it twice on the same
// answer changes nothing the second time.
// `target` is the build the answer is for (target_name()); runs on other builds only are never
// better than medium there.
void apply_l3(Identification& result, const L3Results& results, const std::string& target = std::string());

}  // namespace poniaident
