// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include <map>

#include "poniaident/identify.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <memory>
#include <unordered_map>
#include <unordered_set>

#include "core_rules.h"
#include "dat_index.h"
#include "dat_reader.h"
#include "poniaident/l3.h"
#include "poniaident/messages.h"
#include "poniaident/pack.h"
#include "zip_reader.h"

namespace poniaident {
namespace {

std::string to_lower_copy(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string file_stem(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) name.resize(dot);
    return name;
}

std::string lower_extension(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::uint64_t rom_key(std::uint64_t size, std::uint32_t crc) {
    return (size << 32) | static_cast<std::uint64_t>(crc);
}

void set_reason(Candidate& candidate, Message message) {
    candidate.core_reason = render_english(message);
    candidate.reason = std::move(message);
}

void set_choice(CoreChoice& choice, Message reason, std::vector<Message> notes) {
    choice.reason = render_english(reason);
    choice.reason_msg = std::move(reason);
    choice.notes = std::move(notes);
    choice.note = render_english(choice.notes);
}

// Score = how complete the set is (70%) and how much of the archive belongs to it (30%).
double score_of(double completeness, double purity) {
    return 0.7 * completeness + 0.3 * purity;
}

Confidence confidence_of(double score, double completeness) {
    if (score >= 0.95 && completeness >= 0.95) return Confidence::certain;
    if (score >= 0.70) return Confidence::probable;
    if (score >= 0.35) return Confidence::weak;
    return Confidence::unknown;
}

// The displayed score stays honest; ranking adds two small, deterministic nudges so the
// result is stable rather than depending on which dat happened to be scanned first.
//   name match  : an archive called coh3002c.zip is coh3002c before it is a shared bios set
//   dat order   : when two dats describe the same game, the one loaded first wins the tie
using RomPool = std::unordered_map<std::string, std::unordered_set<std::uint64_t>>;

// How far a cloneof/romof chain is followed before giving up.
constexpr int kAncestorDepth = 4;

bool set_defines_rom(const SetDef& set, const std::string& name) {
    for (const RomDef& rom : set.roms) {
        if (rom.name == name) return true;
    }
    return false;
}

struct RomOwner {
    std::string name;   // the set the rom belongs to
    bool own = false;   // that is the candidate's set itself
    bool bios = false;  // that set is a bios
};

// A rom the archive lacks that belongs to a parent or bios, whether or not it counts as missing.
void note_unsupplied(Candidate& candidate, const RomDef& def, const RomOwner& owner) {
    Candidate::MissingRom rom;
    rom.name = def.name;
    rom.owner = owner.name;
    rom.bios = owner.bios;
    rom.size = def.size;
    rom.crc = def.crc;
    candidate.unsupplied.push_back(std::move(rom));
}

void note_missing(Candidate& candidate, const std::string& owner, bool bios) {
    for (Candidate::MissingGroup& group : candidate.needs) {
        if (group.set == owner) {
            ++group.count;
            return;
        }
    }
    candidate.needs.push_back(Candidate::MissingGroup{owner, 1, bios});
}

void note_missing_rom(Candidate& candidate, const std::string& name, const std::string& owner, bool bios) {
    Candidate::MissingRom rom;
    rom.name = name;
    rom.owner = owner;
    rom.own = owner == candidate.set;
    rom.bios = bios;
    candidate.missing_by.push_back(std::move(rom));
}

// The size + crc keys of one zip, from its central directory (nothing is decompressed).
bool load_zip_keys(const std::filesystem::path& path, std::unordered_set<std::uint64_t>& keys) {
    ZipArchive archive;
    std::string err;
    if (!read_zip(path.string(), archive, err)) return false;
    keys.reserve(archive.entries.size() * 2);
    for (const ZipEntry& item : archive.entries) {
        if (item.size == 0) continue;
        keys.insert(rom_key(item.size, item.crc));
    }
    return true;
}

// Reads the central directory of every zip in a folder. No rom is decompressed, so this is
// cheap even for a folder of a thousand archives, and it is what lets a set see the parent
// and bios zips that sit next to it.
RomPool load_rom_pool(const std::filesystem::path& folder) {
    RomPool pool;
    std::error_code ec;
    std::filesystem::directory_iterator iterator(folder, ec);
    if (ec) return pool;
    for (const std::filesystem::directory_entry& entry : iterator) {
        if (lower_extension(entry.path()) != ".zip") continue;
        std::error_code file_ec;
        if (!entry.is_regular_file(file_ec)) continue;
        std::unordered_set<std::uint64_t> keys;
        if (load_zip_keys(entry.path(), keys)) pool[to_lower_copy(file_stem(entry.path().string()))] = std::move(keys);
    }
    return pool;
}

// The zips of the archive's own folder, the only ones L2 borrows from: what an archive is (its
// best candidate, its L3 key) must not change with what other folders hold. Whether a dependency
// found in another folder is enough is answered separately (DependencyNeed::incomplete_for).
RomLookup folder_lookup(const std::filesystem::path& folder) {
    auto pool = std::make_shared<RomPool>(load_rom_pool(folder));
    return [pool](const std::string& provider_set, const RomDef& rom, std::string& from) {
        if (!rom.has_crc) return false;
        const auto it = pool->find(to_lower_copy(provider_set));
        if (it == pool->end() || it->second.count(rom_key(rom.size, rom.crc)) == 0) return false;
        from = provider_set + ".zip";
        return true;
    };
}

constexpr double kNameMatchBonus = 0.10;
constexpr double kDatOrderBonus = 1e-6;

}  // namespace

const char* to_string(Confidence value) {
    switch (value) {
        case Confidence::certain: return "certain";
        case Confidence::probable: return "probable";
        case Confidence::weak: return "weak";
        default: return "unknown";
    }
}

struct Identifier::Impl {
    Target target = Target::AndroidV7a;
    bool use_full_mame = false;
    std::string hint_core;
    std::size_t hint_matched = 0;
    std::size_t hint_total = 0;
    std::string system_filter;
    struct Loaded {
        std::unique_ptr<DatIndex> index;
        std::string core;
    };

    std::vector<Loaded> dats;
    std::size_t total_sets = 0;
    L3Results l3;  // published real-run results, empty unless load_l3 was called

    // set name -> driver file, filled from every dat that carries one. This is what lets a
    // dat whose driver field is missing or spelled differently still say "this is PGM".
    struct DriverRef {
        std::string sourcefile;
        std::string from_core;
    };
    std::unordered_map<std::string, DriverRef> driver_by_name;

    void index_drivers(const DatIndex& index, const std::string& core) {
        for (std::size_t i = 0; i < index.set_count(); ++i) {
            const SetDef* set = index.set_at(i);
            if (!set || set->sourcefile.empty()) continue;
            if (driver_by_name.find(set->name) == driver_by_name.end()) {
                driver_by_name.emplace(set->name, DriverRef{set->sourcefile, core});
            }
        }
    }

    DriverRef find_driver(const SetDef& set) const {
        auto it = driver_by_name.find(set.name);
        if (it != driver_by_name.end()) return it->second;
        if (!set.parent.empty()) {
            it = driver_by_name.find(set.parent);
            if (it != driver_by_name.end()) return it->second;
        }
        if (!set.romof.empty()) {
            it = driver_by_name.find(set.romof);
            if (it != driver_by_name.end()) return it->second;
        }
        return DriverRef{};
    }
};

Identifier::Identifier() : impl_(new Impl()) {}

void Identifier::set_target(Target target) { impl_->target = target; }
void Identifier::set_use_full_mame(bool enabled) { impl_->use_full_mame = enabled; }

void Identifier::set_collection_context(const std::string& core, std::size_t matched,
                                        std::size_t total) {
    impl_->hint_core = core;
    impl_->hint_matched = matched;
    impl_->hint_total = total;
}

void Identifier::set_system(const std::string& system) { impl_->system_filter = system; }

Identifier::~Identifier() { delete impl_; }
bool Identifier::load_dat(const std::string& path, std::string& err) {
    std::vector<SetDef> sets;
    if (!read_dat(path, sets, err)) return false;

    Impl::Loaded loaded;
    loaded.index.reset(new DatIndex());
    loaded.index->build(sets);
    loaded.core = core_from_dat_path(path);

    impl_->total_sets += loaded.index->set_count();
    impl_->index_drivers(*loaded.index, loaded.core);
    impl_->dats.push_back(std::move(loaded));
    return true;
}

bool Identifier::load_pack(const std::string& path, std::string& err) {
    std::vector<PackSource> sources;
    if (!read_pack(path, sources, err)) return false;
    adopt_pack(sources);
    return true;
}

bool Identifier::load_pack_memory(const void* buffer, std::size_t length, std::string& err) {
    std::vector<PackSource> sources;
    if (!read_pack_memory(buffer, length, sources, err)) return false;
    adopt_pack(sources);
    return true;
}

void Identifier::adopt_pack(std::vector<PackSource>& sources) {
    for (PackSource& source : sources) {
        Impl::Loaded loaded;
        loaded.index.reset(new DatIndex());
        loaded.index->build(source.sets);
        loaded.core = source.core;
        // The sets were copied into the index; release the pack's own copy right away.
        source.sets.clear();
        source.sets.shrink_to_fit();

        impl_->total_sets += loaded.index->set_count();
        impl_->index_drivers(*loaded.index, loaded.core);
        impl_->dats.push_back(std::move(loaded));
    }
}

bool Identifier::load_l3(const std::string& path, std::string& err) {
    return impl_->l3.load_tsv(path, err);
}

std::size_t Identifier::set_count() const { return impl_->total_sets; }

std::vector<std::string> Identifier::dats() const {
    std::vector<std::string> out;
    out.reserve(impl_->dats.size());
    for (const Impl::Loaded& loaded : impl_->dats) out.push_back(loaded.core);
    return out;
}

bool Identifier::identify(const std::string& archive_path, Identification& out,
                          std::string& err) const {
    // A split romset is only complete together with the parent and bios zips next to it, so the
    // default answer already looks at the folder. A caller that scans many archives passes its
    // own pool instead, to avoid reading the same directory once per archive.
    std::filesystem::path folder = std::filesystem::path(archive_path).parent_path();
    if (folder.empty()) folder = ".";
    return identify(archive_path, out, err, folder_lookup(folder));
}

bool Identifier::identify(const std::string& archive_path, Identification& out, std::string& err,
                          const RomLookup& lookup) const {
    out = Identification();
    out.path = archive_path;

    ZipArchive archive;
    if (!read_zip(archive_path, archive, err)) return false;
    out.entry_count = archive.entries.size();
    {
        std::vector<std::uint32_t> crcs;
        crcs.reserve(archive.entries.size());
        for (const ZipEntry& entry : archive.entries) {
            if (counts_in_archive_hash(entry.name, entry.size)) crcs.push_back(entry.crc);
        }
        if (!crcs.empty()) out.archive_hash = crc_list_hash(std::move(crcs));
    }
    if (archive.entries.empty()) return true;

    const std::string stem = file_stem(archive_path);

    // Does any loaded dat describe a set under this exact name? Checked once, across every dat,
    // because a hardware zip is often described by one dat while only its borrowers are
    // described by another. Everything below needs this: it is the difference between "this
    // zip is a diff package of X" and "this zip is X".
    bool stem_is_set = false;
    for (const Impl::Loaded& loaded : impl_->dats) {
        const SetDef* named = loaded.index->find(stem);
        if (named && !named->roms.empty()) {
            stem_is_set = true;
            break;
        }
    }

    std::vector<Candidate> candidates;

    // A set named by a cloneof / romof: in the dat the candidate comes from, else in another loaded
    // dat (FBNeo's arcade dat names neogeo and pgm as romof but does not describe them).
    auto find_set = [this](const std::string& name, const DatIndex& own) -> const SetDef* {
        if (const SetDef* found = own.find(name)) return found;
        for (const auto& dat : impl_->dats) {
            if (const SetDef* found = dat.index->find(name)) return found;
        }
        return nullptr;
    };
    // Whether the set `child` borrows from under `name` is a bios. A dat that describes it says so;
    // otherwise a romof that is not also the cloneof is a bios by the listxml convention.
    auto is_bios_set = [&find_set](const SetDef& child, const std::string& name, const DatIndex& own) {
        if (const SetDef* found = find_set(name, own)) return found->is_bios;
        return child.parent != name && child.romof == name;
    };
    // The set a missing rom belongs to: the first ancestor that defines it (in any loaded dat); a
    // rom the dat marks as merged whose ancestor no dat describes belongs to the ancestor it names.
    // Falls back to the set itself.
    auto owner_of = [&find_set, &is_bios_set](const SetDef& set, const DatIndex& own, const RomDef& rom) {
        RomOwner out;
        const SetDef* walk = &set;
        for (int depth = 0; depth < kAncestorDepth && walk; ++depth) {
            const std::string next = !walk->parent.empty() ? walk->parent : walk->romof;
            if (next.empty()) break;
            const SetDef* ancestor = find_set(next, own);
            if (!ancestor) {
                if (rom.merge) {
                    out.name = next;
                    out.bios = is_bios_set(*walk, next, own);
                    return out;
                }
                break;
            }
            if (set_defines_rom(*ancestor, rom.name)) {
                out.name = ancestor->name;
                out.bios = ancestor->is_bios;
                return out;
            }
            walk = ancestor;
        }
        out.name = set.name;
        out.own = true;
        return out;
    };

    for (std::size_t dat_rank = 0; dat_rank < impl_->dats.size(); ++dat_rank) {
        const DatIndex& index = *impl_->dats[dat_rank].index;
        const std::string& dat_core = impl_->dats[dat_rank].core;

        const std::vector<DatIndex::Hit> hits = index.match(archive);
        for (const DatIndex::Hit& hit : hits) {
            const SetDef* set = index.set_at(hit.set);
            if (!set || set->roms.empty()) continue;

            // A hit built only from shared hardware files (bios, pal, sound roms) names the
            // hardware, not the game. That is still a useful answer when the dat itself calls
            // the set a bios; for a game it means the archive is something else entirely.
            if (hit.identifying == 0 && !set->is_bios) continue;

            // A driver set (konamigx, pgm, naomi) describes the hardware a dozen games share.
            // When a partial game zip happens to satisfy it, it would otherwise win on score
            // and answer "this is konamigx", which is not a game at all. A set the dat itself
            // calls a bios is the exception: the archive may simply be that bios zip, and the
            // user needs to know it is there and what it is for.
            if (!set->is_bios && index.is_hardware_set(set->name)) continue;

            // The dat may not describe the driver (or spell it the other way); another loaded
            // dat that knows the same set name fills that in. No guessing involved.
            std::string driver = set->sourcefile;
            std::string driver_from;
            if (driver.empty()) {
                const Impl::DriverRef ref = impl_->find_driver(*set);
                driver = ref.sourcefile;
                driver_from = ref.from_core;
            }

            Candidate candidate;
            candidate.set = set->name;
            candidate.dat = dat_core;
            candidate.matched = hit.matched;
            candidate.identifying = hit.identifying;
            candidate.bios = set->is_bios;
            candidate.expected = set->roms.size();
            candidate.name_match = set->name == stem;
            candidate.title = set->title;
            candidate.driver_status = set->driver_status;
            candidate.baddump = set->baddump;
            candidate.nodump = set->nodump;

            // Split romsets keep the parent's and the bios' files in their own zips. A rom that
            // is missing here but shipped by an ancestor set in the same folder is not missing.
            std::size_t present = 0;
            // Bios zips ship several revisions of the same file and a game set usually needs
            // only one of them, so a bios rom that the folder's bios zip does not carry at that
            // exact revision must not make a usable set look broken. Bios roms only count
            // against the set when the bios zip is missing altogether.
            std::size_t bios_expected = 0;
            std::size_t bios_present = 0;
            std::vector<std::pair<std::string, std::string>> bios_missing;  // rom, owning bios set
            std::vector<std::string> inherited_from;
            for (std::size_t r = 0; r < set->roms.size(); ++r) {
                if (hit.rom_matched[r]) {
                    ++present;
                    continue;
                }
                const RomDef& rom = set->roms[r];
                const RomOwner owner = owner_of(*set, index, rom);

                // Split romsets keep the parent's and the bios' files in their own zips: try every
                // ancestor's zip by name, also when no loaded dat describes that ancestor.
                bool borrowed = false;
                if (lookup) {
                    const SetDef* current = set;
                    for (int depth = 0; depth < kAncestorDepth && current; ++depth) {
                        const std::string next = !current->parent.empty() ? current->parent : current->romof;
                        if (next.empty()) break;
                        std::string from;
                        if (lookup(next, rom, from)) {
                            ++candidate.inherited;
                            ++present;
                            if (is_bios_set(*current, next, index)) {
                                ++bios_expected;
                                ++bios_present;
                            }
                            if (std::find(inherited_from.begin(), inherited_from.end(), from) == inherited_from.end()) {
                                inherited_from.push_back(from);
                            }
                            borrowed = true;
                            break;
                        }
                        current = find_set(next, index);
                    }
                }
                if (borrowed) continue;

                if (!owner.own) note_unsupplied(candidate, rom, owner);
                if (owner.bios && lookup) {
                    // Not in this zip and not in the bios zip: maybe only another revision of it.
                    ++bios_expected;
                    bios_missing.emplace_back(rom.name, owner.name);
                } else {
                    candidate.missing.push_back(rom.name);
                    note_missing(candidate, owner.name, owner.bios);
                    note_missing_rom(candidate, rom.name, owner.name, owner.bios);
                }
            }
            candidate.inherited_from = std::move(inherited_from);

            if (bios_present > 0 && candidate.expected > bios_expected) {
                // The bios zip is there; the revision differences are not a defect.
                candidate.expected -= bios_expected;
                present -= bios_present;
            } else {
                // No usable bios zip: report it, that is what the user has to fix.
                for (const auto& item : bios_missing) {
                    candidate.missing.push_back(item.first);
                    note_missing(candidate, item.second, true);
                    note_missing_rom(candidate, item.first, item.second, true);
                }
            }

            // Biggest gap first, and the set's own roms are already in missing/expected.
            std::sort(candidate.needs.begin(), candidate.needs.end(),
                      [](const Candidate::MissingGroup& a, const Candidate::MissingGroup& b) {
                          if (a.count != b.count) return a.count > b.count;
                          return a.set < b.set;
                      });

            candidate.completeness = candidate.expected == 0
                                         ? 1.0
                                         : static_cast<double>(present) /
                                               static_cast<double>(candidate.expected);
            candidate.purity = static_cast<double>(hit.matched_entries) /
                               static_cast<double>(archive.entries.size());
            candidate.score = score_of(candidate.completeness, candidate.purity);
            candidate.rank_score = candidate.score +
                                   (candidate.name_match ? kNameMatchBonus : 0.0) -
                                   kDatOrderBonus * static_cast<double>(dat_rank);
            candidate.confidence = confidence_of(candidate.score, candidate.completeness);

            // A merged pack carries the set's own files and then some: the files of its clones
            // or of the bios it uses. Loading only needs the set's own files, so a complete set
            // with extras is as good as a tidy one, provided the extras really belong to the
            // same family and are not files of some unrelated game.
            // Only when the archive is named after this very set: a complete set under another
            // name is the parent of what the user holds, and promoting it to certain would be
            // exactly the wrong-game answer this tool must not give.
            if (candidate.name_match && candidate.completeness >= 1.0 - 1e-9 &&
                candidate.missing.empty() && candidate.confidence != Confidence::certain) {
                std::unordered_set<std::uint64_t> own;
                for (const RomDef& rom : set->roms) {
                    if (rom.has_crc) own.insert(rom_key(rom.size, rom.crc));
                }
                std::size_t extras = 0, explained = 0;
                for (const ZipEntry& item : archive.entries) {
                    if (item.size == 0) continue;
                    const std::uint64_t key = rom_key(item.size, item.crc);
                    if (own.count(key)) continue;
                    ++extras;
                    if (index.key_in_family(key, *set)) ++explained;
                }
                if (extras > 0 && explained * 2 >= extras) {
                    candidate.merged = true;
                    candidate.extras = extras;
                    candidate.confidence = Confidence::certain;
                }
            }

            // A certain result has nothing to act on; a bios file it could optionally use is
            // noise there. Only sets that might not run carry a "needs" list.
            if (candidate.confidence == Confidence::certain) candidate.needs.clear();

            candidate.system = "";
            const CoreSuggestion suggestion = suggest_core(driver, driver_from, dat_core);
            candidate.system = suggestion.system;
            candidate.core = suggestion.core;
            set_reason(candidate, suggestion.message);

            candidates.push_back(std::move(candidate));
        }
    }

    // When the archive's own name is a set in some dat family, that family is what the user
    // means; another family's set that merely shares files with it (often by borrowing a parent
    // zip from the same folder) must not outrank it. Only applies when more than one family
    // is loaded and the name does not appear in all of them; with no match left in those
    // families the full list stays.
    if (stem_is_set && impl_->system_filter.empty()) {
        std::vector<std::string> named_families;
        for (const Impl::Loaded& loaded : impl_->dats) {
            const SetDef* named = loaded.index->find(stem);
            if (!named || named->roms.empty()) continue;
            const std::string family = dat_family(loaded.core);
            if (std::find(named_families.begin(), named_families.end(), family) ==
                named_families.end()) {
                named_families.push_back(family);
            }
        }
        std::vector<Candidate> in_family;
        for (const Candidate& candidate : candidates) {
            if (std::find(named_families.begin(), named_families.end(), dat_family(candidate.dat)) !=
                named_families.end()) {
                in_family.push_back(candidate);
            }
        }
        if (!in_family.empty() && in_family.size() < candidates.size()) {
            candidates = std::move(in_family);
        }
    }

    // The same set name can be described by several dats, each with its own rom list (a MAME
    // and an FBNeo dat differ in file names and splits). Keep the definition that matches this
    // archive best; the dat order only decides when two definitions match equally well.
    {
        std::unordered_map<std::string, std::size_t> best_by_key;  // set name + core
        std::vector<Candidate> kept;
        kept.reserve(candidates.size());
        for (Candidate& candidate : candidates) {
            const std::string key = candidate.set + '\x1f' + candidate.core;
            const auto it = best_by_key.find(key);
            if (it == best_by_key.end()) {
                best_by_key.emplace(key, kept.size());
                kept.push_back(std::move(candidate));
                continue;
            }
            Candidate& current = kept[it->second];
            if (candidate.score > current.score + 1e-9 ||
                (candidate.score > current.score - 1e-9 && candidate.rank_score > current.rank_score)) {
                current = std::move(candidate);
            }
        }

        // Two dats can explain the same archive equally well while naming different cores (the
        // same romset is shipped for both). That is a genuine either/or and the user should see
        // it. A dat that only half explains the archive is not an alternative, it is just a
        // different rom list, so it stays dropped.
        //
        // The platform folder already says which system this is (MAME, FBNeo). Two dats can
        // describe the same romset equally well; without that, the load order decides and the
        // user is told to run a core the collection does not use. So the restriction happens
        // here, before the best-per-set comparison: otherwise a good MAME match would eliminate
        // the FBNeo candidate the folder actually asked for.
        std::vector<Candidate> landing;
        std::vector<Candidate> matching_system;
        matching_system.reserve(kept.size());
        for (Candidate& candidate : kept) {
            const std::string family = dat_family(candidate.dat);
            if (impl_->system_filter.empty() || family.empty() || family == impl_->system_filter) {
                matching_system.push_back(std::move(candidate));
            } else {
                landing.push_back(std::move(candidate));
            }
        }
        if (matching_system.empty() && !landing.empty()) {
            // Nothing in this folder's system fits. Keep the best answer from the other side,
            // marked so the user is told the romset belongs somewhere else.
            Candidate& best =
                *std::max_element(landing.begin(), landing.end(),
                                  [](const Candidate& a, const Candidate& b) {
                                      return a.rank_score < b.rank_score;
                                  });
            best.wrong_system = true;
            set_reason(best, make_message("other_dat_family",
                                          {impl_->system_filter, dat_family(best.dat)}));
            matching_system.push_back(std::move(best));
        }

        std::unordered_map<std::string, double> best_for_set;
        for (const Candidate& candidate : matching_system) {
            const auto it = best_for_set.find(candidate.set);
            if (it == best_for_set.end() || candidate.completeness > it->second) {
                best_for_set[candidate.set] = candidate.completeness;
            }
        }
        std::vector<Candidate> survivors;
        survivors.reserve(matching_system.size());
        for (Candidate& candidate : matching_system) {
            if (candidate.completeness >= best_for_set[candidate.set] - 1e-9) {
                survivors.push_back(std::move(candidate));
            }
        }
        candidates = std::move(survivors);
    }

    // A split romset's zip holds only the files that differ from its parent; those files exist
    // under no other set name, so all of them matching identifies the set even though the
    // parent zip is not in the folder yet. That is what turns a diff package of 2/52 files, weak,
    // into "matching, parent zip missing".
    const bool answered = std::any_of(candidates.begin(), candidates.end(), [](const Candidate& c) {
        return !c.bios &&
               (c.confidence == Confidence::certain || c.confidence == Confidence::probable);
    });
    if (!answered) {
        for (std::size_t dat_rank = 0; dat_rank < impl_->dats.size(); ++dat_rank) {
            const DatIndex& index = *impl_->dats[dat_rank].index;
            const std::string& dat_core = impl_->dats[dat_rank].core;

            for (const DatIndex::SplitHit& hit : index.split_match(archive)) {
                const SetDef* set = index.set_at(hit.set);
                if (!set || set->roms.empty()) continue;
                if (index.is_hardware_set(set->name)) continue;
                const std::size_t own = index.own_keys(hit.set).size();
                if (own == 0) continue;

                // The archive being a set in its own right outranks "its files happen to be a
                // clone's own files". Without this, a parent zip can be reported as one of its
                // clones, which is exactly backwards.
                if (stem_is_set && set->name != stem) continue;

                // Half a diff package is not a diff package: the point of this pass is that the
                // set's own files are all here. Below four fifths, the ordinary path keeps it.
                if (static_cast<double>(hit.matched) / static_cast<double>(own) < 0.8) continue;

                std::string driver = set->sourcefile;
                std::string driver_from;
                if (driver.empty()) {
                    const Impl::DriverRef ref = impl_->find_driver(*set);
                    driver = ref.sourcefile;
                    driver_from = ref.from_core;
                }

                Candidate candidate;
                candidate.set = set->name;
                candidate.dat = dat_core;
                candidate.split_package = true;
                candidate.name_match = set->name == stem;
                candidate.title = set->title;
                candidate.driver_status = set->driver_status;
                candidate.baddump = set->baddump;
                candidate.nodump = set->nodump;
                candidate.matched = hit.matched;
                candidate.identifying = hit.matched;
                candidate.expected = own;
                candidate.completeness = hit.matched >= own
                                             ? 1.0
                                             : static_cast<double>(hit.matched) /
                                                   static_cast<double>(own);
                candidate.purity = 1.0;
                candidate.score = score_of(candidate.completeness, candidate.purity);
                candidate.rank_score = candidate.score +
                                       (candidate.name_match ? kNameMatchBonus : 0.0) -
                                       kDatOrderBonus * static_cast<double>(dat_rank);
                candidate.confidence = candidate.completeness >= 1.0 - 1e-9
                                           ? Confidence::certain
                                           : confidence_of(candidate.score,
                                                           candidate.completeness);

                const std::string parent = !set->parent.empty() ? set->parent : set->romof;
                if (!parent.empty()) {
                    const SetDef* parent_set = index.find(parent);
                    // A bios is not a parent: the game is a normal set whose bios zip is not
                    // here, and the ordinary path already reports that as a missing bios.
                    if (parent_set && parent_set->is_bios) continue;
                    candidate.needs_parent = parent;
                    Candidate::MissingGroup group;
                    group.set = parent;
                    group.count = parent_set ? parent_set->roms.size() : 0;
                    candidate.needs.push_back(group);
                }

                const CoreSuggestion suggestion = suggest_core(driver, driver_from, dat_core);
                candidate.system = suggestion.system;
                candidate.core = suggestion.core;
                set_reason(candidate, suggestion.message);

                candidates.push_back(std::move(candidate));
            }
        }
    }

    // A revision of a named set: the zip is called after a set and carries that set's rom file
    // names, but a few files were swapped (translation, patch), so the checksums no longer
    // match. Only when nothing confident was found, and only when the archive name itself is
    // the set name; a different game never gets promoted this way.
    const bool confident = std::any_of(candidates.begin(), candidates.end(), [](const Candidate& c) {
        return !c.bios &&
               (c.confidence == Confidence::certain || c.confidence == Confidence::probable);
    });
    if (!confident && stem_is_set) {
        std::unordered_map<std::string, std::uint64_t> entry_keys;
        for (const ZipEntry& item : archive.entries) {
            entry_keys[to_lower_copy(item.name)] = rom_key(item.size, item.crc);
        }
        const Candidate* best_existing = nullptr;
        Candidate best;
        double best_cover = 0.0;
        for (std::size_t dat_rank = 0; dat_rank < impl_->dats.size(); ++dat_rank) {
            const DatIndex& index = *impl_->dats[dat_rank].index;
            const SetDef* set = index.find(stem);
            if (!set || set->roms.empty() || set->is_bios || index.is_hardware_set(set->name)) {
                continue;
            }

            std::size_t named = 0, same = 0;
            for (const RomDef& rom : set->roms) {
                const auto it = entry_keys.find(to_lower_copy(rom.name));
                if (it == entry_keys.end()) continue;
                ++named;
                if (rom.has_crc && it->second == rom_key(rom.size, rom.crc)) ++same;
            }
            // Files that belong to the set by name, over everything in the archive.
            std::size_t in_set = 0;
            for (const ZipEntry& item : archive.entries) {
                const std::string lower = to_lower_copy(item.name);
                for (const RomDef& rom : set->roms) {
                    if (to_lower_copy(rom.name) == lower) {
                        ++in_set;
                        break;
                    }
                }
            }
            const double purity =
                static_cast<double>(in_set) / static_cast<double>(archive.entries.size());
            // A split set lists the parent's files too, so the archive may legitimately hold only
            // part of them; the ones it lacks must then exist in the folder pool.
            std::size_t borrowed = 0;
            if (lookup) {
                for (const RomDef& rom : set->roms) {
                    if (entry_keys.count(to_lower_copy(rom.name))) continue;
                    const std::string parent = !set->parent.empty() ? set->parent : set->romof;
                    std::string from;
                    if (!parent.empty() && lookup(parent, rom, from)) ++borrowed;
                }
            }
            const double total_cover =
                static_cast<double>(named + borrowed) / static_cast<double>(set->roms.size());
            if (total_cover < 0.9 || purity < 0.8 || named == 0) continue;
            if (total_cover <= best_cover) continue;

            best_cover = total_cover;
            best = Candidate();
            best.set = set->name;
            best.dat = impl_->dats[dat_rank].core;
            best.revised = true;
            best.name_match = true;
            best.title = set->title;
            best.driver_status = set->driver_status;
            best.baddump = set->baddump;
            best.nodump = set->nodump;
            best.matched = same;
            best.identifying = named;
            best.expected = set->roms.size();
            best.changed = named - same;
            best.absent = set->roms.size() - named - borrowed;
            best.completeness = static_cast<double>(same + borrowed) /
                                static_cast<double>(set->roms.size());
            best.purity = purity;
            best.score = total_cover * purity;
            best.rank_score = best.score;
            best.confidence = Confidence::probable;

            std::string driver = set->sourcefile;
            std::string driver_from;
            if (driver.empty()) {
                const Impl::DriverRef ref = impl_->find_driver(*set);
                driver = ref.sourcefile;
                driver_from = ref.from_core;
            }
            const CoreSuggestion suggestion = suggest_core(driver, driver_from, best.dat);
            best.system = suggestion.system;
            best.core = suggestion.core;
            set_reason(best, make_message("revision_candidate",
                                          {set->name, std::to_string(best.changed)}));
            best_existing = &best;
        }
        if (best_existing) {
            // Drop weaker answers about the same set; the revision explains them.
            candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                            [&best](const Candidate& c) {
                                                return c.set == best.set && !c.bios;
                                            }),
                             candidates.end());
            candidates.push_back(best);
        }
    }

    // Still nothing: the archive shares no file with any set, so it is probably a hack of a
    // game the dats do describe. Name the relation, and say plainly that nothing was verified.
    const bool any_file_matched = std::any_of(candidates.begin(), candidates.end(),
                                             [](const Candidate& c) { return c.matched > 0; });
    if (!any_file_matched) {
        for (std::size_t cut = 1; cut <= 4 && candidates.empty(); ++cut) {
            if (stem.size() <= cut + 3) break;
            const std::string base = stem.substr(0, stem.size() - cut);
            for (std::size_t dat_rank = 0; dat_rank < impl_->dats.size() && candidates.empty();
                 ++dat_rank) {
                const DatIndex& index = *impl_->dats[dat_rank].index;
                const SetDef* set = index.find(base);
                if (!set || set->is_bios || set->roms.empty()) continue;
                if (index.is_hardware_set(set->name)) continue;

                Candidate candidate;
                candidate.set = set->name;
                candidate.dat = impl_->dats[dat_rank].core;
                candidate.relation_only = true;
                candidate.confidence = Confidence::unknown;
                candidate.expected = set->roms.size();
                set_reason(candidate,
                           make_message("name_relation_only", {impl_->dats[dat_rank].core}));
                candidates.push_back(std::move(candidate));
            }
        }
    }

    // A zip named after something no dat describes is not that set, even when most of its
    // files match one. A Chinese re-release (a mahjong machine, a hacked fighting game) ships a
    // whole parent romset with a few files swapped, so it scores high on the parent and would
    // be reported as a different game - the one thing this tool must not do. Say what is true:
    // the dat has no such set, and this is the closest thing in it. Only a byte-identical
    // content under another name keeps its score, because that really does run.
    if (!stem_is_set) {
        for (Candidate& candidate : candidates) {
            if (candidate.name_match || candidate.relation_only || candidate.bios) continue;
            candidate.alias = true;
            candidate.alias_exact = candidate.completeness >= 1.0 - 1e-9 &&
                                    candidate.purity >= 1.0 - 1e-9 &&
                                    !candidate.split_package;
            if (candidate.alias_exact) {
                set_reason(candidate, make_message("alias_identical", {candidate.set}));
            } else {
                if (candidate.confidence != Confidence::unknown) {
                    candidate.confidence = Confidence::weak;
                }
                // A different game that shares files is not an answer to "which core": there is
                // nothing to run here, only something to look at.
                candidate.core.clear();
                set_reason(candidate,
                           make_message("alias_closest",
                                        {stem, candidate.set, std::to_string(candidate.matched),
                                         std::to_string(candidate.expected)}));
            }
        }
    }

    // An archive whose own name is the set name, and which holds every file that set needs, is
    // that set. A merged pack named viewpoin.zip carries the parent's files too, which makes the
    // parent score higher on purity alone; the name plus a complete set still settles it.
    auto tier_of = [](const Candidate& candidate) {
        const bool complete = candidate.completeness >= 1.0 - 1e-9;
        int tier = complete && candidate.name_match ? 2 : (complete ? 1 : 0);
        // A bios the archive is not named after is a note about the hardware, not an answer to
        // "which game is this": any real game candidate outranks it.
        if (candidate.bios && !candidate.name_match) tier -= 3;
        return tier;
    };

    std::sort(candidates.begin(), candidates.end(), [&tier_of](const Candidate& a, const Candidate& b) {
        const int tier_a = tier_of(a);
        const int tier_b = tier_of(b);
        if (tier_a != tier_b) return tier_a > tier_b;
        if (a.rank_score != b.rank_score) return a.rank_score > b.rank_score;
        if (a.score != b.score) return a.score > b.score;
        if (a.matched != b.matched) return a.matched > b.matched;
        if (a.missing.size() != b.missing.size()) return a.missing.size() < b.missing.size();
        return a.set < b.set;
    });
    // The archive name is the user's own claim about what the file is. When the searched system
    // does describe a set by that name, but another set scores better (the MAME and FBNeo rom
    // lists for one game differ, so a MAME layout barely matches the FBNeo set), answering with
    // the other set is the one sentence nobody can use: "kof98.zip is really kof98rat". Name
    // the set the user asked about, report how little of it matches, and say what does match.
    if (!impl_->system_filter.empty() && candidates.size() > 1 && stem_is_set) {
        auto named = std::find_if(candidates.begin(), candidates.end(),
                                  [&stem](const Candidate& c) { return c.set == stem; });
        if (named != candidates.end() && candidates.front().set != stem && named->matched > 0) {
            Candidate promoted = std::move(*named);
            const std::string rival = candidates.front().set;
            candidates.erase(named);
            promoted.confidence = Confidence::weak;
            set_reason(promoted, make_message("name_but_few_files",
                                              {stem, std::to_string(promoted.matched),
                                               std::to_string(promoted.expected), rival}));
            candidates.insert(candidates.begin(), std::move(promoted));
        }
    }

    if (candidates.size() > 3) candidates.resize(3);

    // Each candidate names a set of one dat; its content key is that dat's definition of the set.
    for (Candidate& candidate : candidates) {
        for (const Impl::Loaded& loaded : impl_->dats) {
            if (loaded.core != candidate.dat) continue;
            const SetDef* set = loaded.index->find(candidate.set);
            if (!set) continue;
            std::vector<std::uint32_t> crcs;
            crcs.reserve(set->roms.size());
            for (const RomDef& rom : set->roms) {
                if (rom.has_crc) crcs.push_back(rom.crc);
            }
            if (!crcs.empty()) candidate.crc_set_hash = crc_list_hash(std::move(crcs));
            break;
        }
    }

    if (!candidates.empty()) out.dat_core = candidates.front().core;
    out.candidates = std::move(candidates);
    out.core_choice = choose_core(out.candidates, impl_->target, impl_->use_full_mame);
    if (!out.candidates.empty() && out.candidates.front().bios) {
        const Candidate& best = out.candidates.front();
        out.is_bios = best.name_match || best.confidence == Confidence::certain;
        out.bundled_bios = !out.is_bios;
    }

    // A bios zip is not a game and is never launched, so naming a core for it only confuses:
    // the useful statement is "this is the bios dat X describes, keep it".
    if (out.core_choice.core.empty() && out.is_bios && !out.candidates.front().dat.empty()) {
        // Full MAME's own bios zips name no core while that core is switched off.
        if (impl_->use_full_mame || out.candidates.front().dat != "mamearcade") {
            out.core_choice.core = out.candidates.front().dat;
        }
        set_choice(out.core_choice, make_message("bios_not_a_game"), {});
    }

    // Nothing recognised it, but the collection it sits in says what to try first. Only when
    // there is no answer at all: a candidate that was held back as "closest thing in the dat"
    // already said why, and adding a core would undo that.
    if (out.core_choice.core.empty() && !impl_->hint_core.empty() && out.entry_count > 0 &&
        (out.candidates.empty() || out.candidates.front().relation_only || out.bundled_bios)) {
        out.core_choice.core = impl_->hint_core;
        out.core_choice.inferred = true;
        set_choice(out.core_choice,
                   make_message("inferred_from_folder",
                                {std::to_string(impl_->hint_matched),
                                 std::to_string(impl_->hint_total), impl_->hint_core}),
                   {make_message("inferred_may_be_unknown")});
    }

    // A "different game that shares files" answer carries no core on purpose; keep it that way.
    const bool held_back = !out.candidates.empty() && out.candidates.front().alias &&
                           !out.candidates.front().alias_exact;
    if (!held_back) append_fallbacks(out.core_choice, impl_->target, 3, impl_->use_full_mame);
    // Last, once the option list is complete: a core reported to fail can only make way for an
    // option that is already in the list, fallbacks included.
    if (!impl_->l3.empty()) apply_l3(out, impl_->l3, target_name(impl_->target));
    return true;
}

bool Identifier::scan_tree(const std::string& root, std::vector<Identification>& out,
                           std::vector<std::string>& errors, const FolderSink& sink,
                           bool inherit) const {
    namespace fs = std::filesystem;

    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        errors.push_back("cannot read folder: " + root);
        return false;
    }

    std::vector<fs::path> folders;
    folders.push_back(fs::path(root));
    fs::recursive_directory_iterator iterator(
        root, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    while (!ec && iterator != end) {
        std::error_code entry_ec;
        if (iterator->is_directory(entry_ec) && !iterator->is_symlink(entry_ec)) {
            folders.push_back(iterator->path());
        }
        iterator.increment(ec);
    }
    std::sort(folders.begin(), folders.end());

    out.clear();
    for (const fs::path& folder : folders) {
        std::vector<Identification> results;
        std::vector<std::string> folder_errors;
        if (!scan_folder(folder.string(), results, folder_errors, inherit)) {
            for (std::string& message : folder_errors) errors.push_back(std::move(message));
            continue;
        }
        for (std::string& message : folder_errors) errors.push_back(std::move(message));
        if (results.empty()) continue;
        const bool keep_going = !sink || sink(folder.string(), results);
        for (Identification& result : results) out.push_back(std::move(result));
        if (!keep_going) break;
    }
    return true;
}

bool Identifier::scan_folder(const std::string& folder, std::vector<Identification>& out,
                             std::vector<std::string>& errors, bool inherit) const {
    namespace fs = std::filesystem;

    std::error_code ec;
    fs::directory_iterator iterator(folder, ec);
    if (ec) {
        errors.push_back("cannot read folder: " + ec.message());
        return false;
    }

    std::vector<fs::path> archives;
    for (const fs::directory_entry& entry : iterator) {
        if (lower_extension(entry.path()) != ".zip") continue;
        std::error_code file_ec;
        if (entry.is_regular_file(file_ec)) archives.push_back(entry.path());
    }
    std::sort(archives.begin(), archives.end());

    // One pass over the central directories is cheap and lets every set see its ancestors.
    const RomLookup lookup = inherit ? folder_lookup(folder) : RomLookup();

    out.clear();
    for (const fs::path& path : archives) {
        Identification identification;
        std::string err;
        if (!identify(path.string(), identification, err, lookup)) {
            errors.push_back(path.string() + ": " + err);
            continue;
        }
        out.push_back(std::move(identification));
    }

    // Archives that no dat recognises still have to be answerable: "try the core most of this
    // folder runs on" is honest, it is drawn from the folder itself, and it is marked as a
    // guess so nobody reads it as a verification.
    std::map<std::string, std::size_t> verified_cores;
    for (const Identification& identification : out) {
        if (identification.core_choice.verified && !identification.core_choice.core.empty()) {
            ++verified_cores[identification.core_choice.core];
        }
    }
    if (!verified_cores.empty()) {
        std::string dominant;
        std::size_t dominant_count = 0;
        std::size_t total = 0;
        for (const auto& entry : verified_cores) {
            total += entry.second;
            if (entry.second > dominant_count) {
                dominant = entry.first;
                dominant_count = entry.second;
            }
        }
        for (Identification& identification : out) {
            if (!identification.core_choice.core.empty()) continue;
            if (identification.entry_count == 0) continue;
            // Held back as "no dat has this, here is the closest thing": that answer already
            // says the archive is a different game, so it must not gain a core here.
            const bool held_back = !identification.candidates.empty() &&
                                   identification.candidates.front().alias &&
                                   !identification.candidates.front().alias_exact;
            if (held_back) continue;
            identification.core_choice.core = dominant;
            identification.core_choice.inferred = true;
            set_choice(identification.core_choice,
                       make_message("inferred_from_folder",
                                    {std::to_string(dominant_count), std::to_string(total),
                                     dominant}),
                       {make_message("inferred_may_be_unknown")});
            append_fallbacks(identification.core_choice, impl_->target, 3, impl_->use_full_mame);
            if (!impl_->l3.empty()) apply_l3(identification, impl_->l3, target_name(impl_->target));
        }
    }
    return true;
}

}  // namespace poniaident
