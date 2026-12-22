// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "dat_index.h"

#include <unordered_map>

namespace poniaident {
namespace {

constexpr std::uint64_t kMaxIndexedSize = 1ull << 32;  // the key packs size above crc32

// A file referenced by more sets than this is shared hardware (a bios, a sound rom, a
// common pal dump). Finding one proves the hardware, never the game, so it is excluded
// from the evidence that identifies a set.
constexpr std::uint32_t kSharedRomSets = 16;

std::uint64_t make_key(std::uint64_t size, std::uint32_t crc) {
    return (size << 32) | static_cast<std::uint64_t>(crc);
}

}  // namespace

void DatIndex::build(const std::vector<SetDef>& sets) {
    sets_ = sets;
    by_key_.clear();
    by_name_.clear();
    key_set_count_.clear();
    by_name_.reserve(sets_.size());
    for (std::uint32_t s = 0; s < sets_.size(); ++s) by_name_.emplace(sets_[s].name, s);

    std::size_t total = 0;
    for (const SetDef& set : sets_) total += set.roms.size();
    by_key_.reserve(total);

    for (std::uint32_t s = 0; s < sets_.size(); ++s) {
        const SetDef& set = sets_[s];
        std::vector<std::uint64_t> seen;
        seen.reserve(set.roms.size());

        for (std::uint32_t r = 0; r < set.roms.size(); ++r) {
            const RomDef& rom = set.roms[r];
            if (!rom.has_crc || rom.size == 0 || rom.size >= kMaxIndexedSize) continue;
            const std::uint64_t key = make_key(rom.size, rom.crc);
            by_key_[key].emplace_back(s, r);

            // Count each set once per file, even if the set lists the file twice.
            bool duplicate = false;
            for (const std::uint64_t previous : seen) {
                if (previous == key) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                seen.push_back(key);
                ++key_set_count_[key];
            }
        }
    }
}

std::vector<DatIndex::Hit> DatIndex::match(const ZipArchive& archive) const {
    std::unordered_map<std::uint32_t, Hit> hits;

    for (const ZipEntry& entry : archive.entries) {
        if (entry.size == 0 || entry.size >= kMaxIndexedSize) continue;
        const std::uint64_t key = make_key(entry.size, entry.crc);
        const auto it = by_key_.find(key);
        if (it == by_key_.end()) continue;

        bool shared = false;
        const auto count = key_set_count_.find(key);
        if (count != key_set_count_.end() && count->second > kSharedRomSets) shared = true;

        std::vector<std::uint32_t> seen_in_this_entry;
        seen_in_this_entry.reserve(it->second.size());

        for (const auto& location : it->second) {
            const std::uint32_t set_index = location.first;
            const std::uint32_t rom_index = location.second;

            Hit& hit = hits[set_index];
            if (hit.rom_matched.empty()) {
                hit.set = set_index;
                hit.rom_matched.assign(sets_[set_index].roms.size(), 0);
            }
            if (!hit.rom_matched[rom_index]) {
                hit.rom_matched[rom_index] = 1;
                ++hit.matched;
                if (!shared) ++hit.identifying;
            }
            // Count the archive entry once per set, not once per referencing rom, so that
            // an entry shared by a parent and its clone does not inflate purity.
            bool already_seen = false;
            for (const std::uint32_t seen : seen_in_this_entry) {
                if (seen == set_index) {
                    already_seen = true;
                    break;
                }
            }
            if (!already_seen) {
                seen_in_this_entry.push_back(set_index);
                ++hit.matched_entries;
            }
        }
    }

    std::vector<Hit> out;
    out.reserve(hits.size());
    for (auto& pair : hits) out.push_back(std::move(pair.second));
    return out;
}

}  // namespace poniaident
