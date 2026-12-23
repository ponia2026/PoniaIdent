// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "dat_index.h"

#include <unordered_map>
#include <unordered_set>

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
    romof_refs_.clear();
    clone_refs_.clear();
    own_keys_.clear();
    own_by_key_.clear();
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

    build_split_index();
}

bool DatIndex::key_in_family(std::uint64_t key, const SetDef& set) const {
    auto root_of = [this](const SetDef* walk) {
        for (int depth = 0; depth < 4 && walk; ++depth) {
            const std::string next = !walk->parent.empty() ? walk->parent : walk->romof;
            if (next.empty()) break;
            const SetDef* ancestor = find(next);
            if (!ancestor || ancestor == walk) break;
            walk = ancestor;
        }
        return walk;
    };

    const auto it = by_key_.find(key);
    if (it == by_key_.end()) return false;
    const SetDef* root = root_of(&set);
    for (const auto& location : it->second) {
        if (root_of(&sets_[location.first]) == root) return true;
    }
    return false;
}

bool DatIndex::is_hardware_set(const std::string& name) const {
    const auto borrowed = romof_refs_.find(name);
    if (borrowed == romof_refs_.end() || borrowed->second < 8) return false;
    const auto clones = clone_refs_.find(name);
    return clones == clone_refs_.end() || clones->second == 0;
}

const std::vector<std::uint64_t>& DatIndex::own_keys(std::size_t set) const {
    static const std::vector<std::uint64_t> empty;
    return set < own_keys_.size() ? own_keys_[set] : empty;
}

std::vector<DatIndex::SplitHit> DatIndex::split_match(const ZipArchive& archive) const {
    std::unordered_map<std::uint32_t, std::size_t> counts;
    for (const ZipEntry& entry : archive.entries) {
        if (entry.size == 0 || entry.size >= kMaxIndexedSize) continue;
        const auto it = own_by_key_.find(make_key(entry.size, entry.crc));
        if (it == own_by_key_.end()) continue;
        for (const std::uint32_t set : it->second) ++counts[set];
    }

    // Every entry has to be one of that set's own files. One stranger in the zip means it is
    // not that set's diff package, so it is dropped rather than scored down.
    std::size_t usable = 0;
    for (const ZipEntry& entry : archive.entries) {
        if (entry.size != 0 && entry.size < kMaxIndexedSize) ++usable;
    }
    if (usable == 0) return {};

    std::vector<SplitHit> out;
    for (const auto& pair : counts) {
        if (pair.second != usable) continue;
        SplitHit hit;
        hit.set = pair.first;
        hit.matched = pair.second;
        out.push_back(hit);
    }
    return out;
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

void DatIndex::build_split_index() {
    // Reference counts first: a set borrowed through romof by many games, and cloned by none,
    // is the hardware they share.
    romof_refs_.clear();
    clone_refs_.clear();
    for (const SetDef& set : sets_) {
        if (!set.parent.empty()) ++clone_refs_[set.parent];
        if (!set.romof.empty()) ++romof_refs_[set.romof];
    }

    own_keys_.assign(sets_.size(), {});
    own_by_key_.clear();
    for (std::uint32_t s = 0; s < sets_.size(); ++s) {
        const SetDef& set = sets_[s];
        if (set.roms.empty() || set.is_bios) continue;
        if (set.parent.empty() && set.romof.empty()) continue;

        // What the ancestors already provide is not this set's own file.
        std::unordered_set<std::uint64_t> inherited;
        const SetDef* current = &set;
        for (int depth = 0; depth < 4 && current; ++depth) {
            const std::string next = !current->parent.empty() ? current->parent : current->romof;
            if (next.empty() || next == set.name) break;
            const SetDef* ancestor = find(next);
            if (!ancestor) break;
            for (const RomDef& rom : ancestor->roms) {
                if (rom.has_crc && rom.size > 0 && rom.size < kMaxIndexedSize) {
                    inherited.insert(make_key(rom.size, rom.crc));
                }
            }
            current = ancestor;
        }

        std::unordered_set<std::uint64_t> seen;
        std::vector<std::uint64_t> own;
        own.reserve(set.roms.size());
        for (const RomDef& rom : set.roms) {
            if (!rom.has_crc || rom.size == 0 || rom.size >= kMaxIndexedSize) continue;
            const std::uint64_t key = make_key(rom.size, rom.crc);
            if (inherited.count(key) || !seen.insert(key).second) continue;
            own.push_back(key);
            own_by_key_[key].push_back(s);
        }
        own_keys_[s] = std::move(own);
    }
}

}  // namespace poniaident
