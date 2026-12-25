// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "poniaident/core_choice.h"
#include "poniaident/types.h"

namespace poniaident {

struct PackSource;  // pack.h

// Answers "does this provider set ship that rom?", where the provider is an ancestor of the
// set being identified (its clone parent, or the bios it declares with romof) and its zip
// sits in the same folder. An empty function means no inheritance: only the archive itself
// counts, which is the strict answer for a single file.
using RomLookup = std::function<bool(const std::string& provider_set, const RomDef& rom,
                                     std::string& from)>;

// L2 of the public API (the dat check of an archive's content): identification of one archive,
// and a folder scan. Published L3 results, when loaded, reorder the cores it offers.
// The engine has no Qt and no UI dependency, so the same library builds into the free
// application and into a commercial integration.
class Identifier {
public:
    Identifier();
    ~Identifier();
    Identifier(const Identifier&) = delete;
    Identifier& operator=(const Identifier&) = delete;

    // Loads a MAME or FBNeo style xml dat. Returns false and fills err on failure.
    // May be called more than once: every dat is kept as an independent match source, and
    // the load order is the preference order (first loaded wins a tie). A dat without a
    // driver field still gets an answer, because another loaded dat can supply the driver.
    bool load_dat(const std::string& path, std::string& err);

    // Loads an answer pack (see pack.h): the same sets a dat describes, already compact, so no
    // dat file and no parsing is needed. Every source in the pack is kept as its own match
    // source, in file order. Returns false and fills err when the pack is unreadable.
    bool load_pack(const std::string& path, std::string& err);

    // The same for a pack that is already in memory, such as one embedded in the program as a
    // resource. The buffer is only read during the call; nothing keeps a pointer into it.
    bool load_pack_memory(const void* buffer, std::size_t length, std::string& err);

    // Loads published L3 results (l3_results.tsv, decompressed; see l3.h). Every answer then
    // carries what real runs reported for its content on each offered core, and a core the
    // content is reported to fail on is tried after the others. May be called more than once:
    // the files add up. Returns false and fills err when the file holds no result.
    bool load_l3(const std::string& path, std::string& err);

    // Loads the rollup file (l3_results_rollup.tsv): every content version of a set on a core,
    // used only where the exact results have no line, never better than medium.
    bool load_l3_rollup(const std::string& path, std::string& err);

    // Number of sets described by all loaded dats together.
    std::size_t set_count() const;

    // Core names implied by the loaded dat files, in load order ("mame2010", "fbneo", ...).
    std::vector<std::string> dats() const;

    // Build target the advice is for: the core a system runs on differs between them
    // (32-bit ARM runs "mame" as mame2003_plus). Defaults to android-v7a.
    void set_target(Target target);

    // Whether the full MAME core ("mamearcade") may be offered. Default false: it is several
    // hundred MB and the front end does not ship it. When false, a romset only that core's dat
    // verifies is answered with FBNeo as a blind first try (see message full_mame_off).
    void set_use_full_mame(bool enabled);

    // What most of the folder runs on, so a single archive that no dat knows can still be
    // answered with "try the core the rest of this collection uses". The caller scans once
    // and passes the result; the engine never guesses a core out of thin air.
    void set_collection_context(const std::string& core, std::size_t matched, std::size_t total);

    // Which dat family this folder belongs to ("mame", "fbneo"), taken from the platform
    // folder the front end already knows. Two dats can describe the same romset equally well,
    // and without this the engine picks one by load order - the collection says which one.
    // Empty means no restriction.
    void set_system(const std::string& system);

    // Identifies one archive. Returns false and fills err when the archive cannot be read.
    // The parent and bios zips next to the archive are consulted, because a split romset is
    // only complete together with them.
    bool identify(const std::string& archive_path, Identification& out, std::string& err) const;

    // Same, with a caller supplied provider: scan_folder passes a pool it already built.
    bool identify(const std::string& archive_path, Identification& out, std::string& err,
                  const RomLookup& lookup) const;

    // Identifies every *.zip directly inside folder, sorted by name.
    // inherit=true lets a set borrow the roms of its clone parent and bios zips in the same
    // folder, which is how split romsets are supposed to be laid out.
    // Returns false only when the folder itself cannot be read.
    bool scan_folder(const std::string& folder, std::vector<Identification>& out,
                     std::vector<std::string>& errors, bool inherit = true) const;

    // Called with the results of one folder as soon as that folder is done. Returning false
    // stops the scan after that folder (the results so far are kept).
    using FolderSink = std::function<bool(const std::string& folder,
                                          const std::vector<Identification>& results)>;

    // scan_folder over a folder and every folder below it, one folder at a time: a split
    // romset is only complete together with the zips next to it, so each folder is its own
    // unit. Folders are visited in name order; links are not followed. sink, when given, hears
    // about each finished folder so a front end can show progress and stop early.
    // Returns false only when the root cannot be read.
    bool scan_tree(const std::string& root, std::vector<Identification>& out,
                   std::vector<std::string>& errors, const FolderSink& sink = FolderSink(),
                   bool inherit = true) const;

private:
    void adopt_pack(std::vector<PackSource>& sources);

    struct Impl;
    Impl* impl_;
};

}  // namespace poniaident
