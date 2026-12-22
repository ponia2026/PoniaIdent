// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// Inverted index over a dat file: crc32 + size points back at every (set, rom) that owns
// that exact file. crc32 alone is not enough, small files collide; the size is what keeps
// the lookup honest.
class DatIndex {
public:
    void build(const std::vector<SetDef>& sets);

    std::size_t set_count() const { return sets_.size(); }
    const SetDef* set_at(std::size_t index) const {
        return index < sets_.size() ? &sets_[index] : nullptr;
    }

    // Looks a set up by name, used to walk cloneof/romof chains.
    const SetDef* find(const std::string& name) const {
        const auto it = by_name_.find(name);
        return it == by_name_.end() ? nullptr : &sets_[it->second];
    }

    // One archive entry can complete several sets, so a hit is per set, not per entry.
    struct Hit {
        std::uint32_t set = 0;
        std::size_t matched = 0;          // distinct roms of this set that were found
        std::size_t identifying = 0;      // of those, roms not shared by dozens of sets
        std::size_t matched_entries = 0;  // archive entries that belong to this set
        std::vector<char> rom_matched;
    };

    std::vector<Hit> match(const ZipArchive& archive) const;

private:
    std::vector<SetDef> sets_;
    std::unordered_map<std::uint64_t, std::vector<std::pair<std::uint32_t, std::uint32_t>>> by_key_;
    std::unordered_map<std::string, std::uint32_t> by_name_;
    // How many sets reference a given file. A bios rom can be referenced by hundreds of
    // sets, so matching it says nothing about which game the archive is.
    std::unordered_map<std::uint64_t, std::uint32_t> key_set_count_;
};

}  // namespace poniaident
