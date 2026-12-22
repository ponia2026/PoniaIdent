// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// Answers "does this provider set ship that rom?", where the provider is an ancestor of the
// set being identified (its clone parent, or the bios it declares with romof) and its zip
// sits in the same folder. An empty function means no inheritance: only the archive itself
// counts, which is the strict answer for a single file.
using RomLookup = std::function<bool(const std::string& provider_set, const RomDef& rom,
                                     std::string& from)>;

// L1 + L2 of the public API: identification of one archive, and a folder scan.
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

    // Number of sets described by all loaded dats together.
    std::size_t set_count() const;

    // Core names implied by the loaded dat files, in load order ("mame2010", "fbneo", ...).
    std::vector<std::string> dats() const;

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

private:
    struct Impl;
    Impl* impl_;
};

}  // namespace poniaident
