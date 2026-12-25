// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// L1, platform attribution: which hardware platform a romset belongs to, from the archive file
// name alone. No archive is opened and no dat is read; the only data is an index of
// `romset -> driver source file` (a few hundred KB), so a scan of thousands of files takes
// milliseconds. The answer does not drift with dat versions the way a CRC match can.

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace poniaident {

struct Platform {
    bool known = false;      // the romset is in the index
    std::string sourcefile;  // driver file as the index has it, e.g. "capcom/cps2.cpp"
    std::string platform;    // driver folder and file stem, e.g. "capcom/cps2"
    // A coarse bucket a front end can map to a system folder: cps1, cps2, cps3, neogeo, pgm,
    // pgm2, "device" for MAME device and cpu definitions (not a game), or "arcade" for any other
    // known driver; "unknown" when the romset is not indexed.
    std::string bucket = "unknown";
    // Hardware family in the same words the L2 answer uses for Candidate::system ("cps2",
    // "sega-system16"); the driver stem when no family is known; empty when unknown.
    std::string system;
    // Cores to try, best first, chosen by platform rules only. This is a starting order, not a
    // verification: nothing here says the romset's content matches what that core expects.
    // Ids are the engine's (fbneo, mame2003_plus, mame2010, mamearcade); a front end drops the
    // ones it does not have. Empty for "device" and "unknown".
    std::vector<std::string> cores;
    // The order above comes from a rule for this driver, not from the bucket's general order.
    bool core_rule = false;
    // `platform` says little about the hardware: a catch-all driver folder (misc) or a device.
    bool coarse = false;
};

// "C:\roms\sf2ce.zip" -> "sf2ce". Lower case, folders and a trailing .zip/.7z removed.
std::string romset_name(const std::string& path);

// Driver file -> platform and bucket. An empty source file gives the "unknown" answer.
Platform platform_from_sourcefile(const std::string& sourcefile);

// The index has two forms with the same answers: a text file (`romset<TAB>driver file`, easy to
// diff and rebuild) and a compact binary file (`.pidx`) that is loaded without parsing and
// searched in place. The binary form is what a front end should ship.
//
// Binary layout, all integers little endian:
//   "PIDX" | u32 version (2) | u32 driver_count | u32 set_count | u32 driver_bytes | u32 name_bytes
//   drivers : driver_count x { u16 length, driver file bytes }
//   offsets : set_count x u32, each the start of a record inside the name block
//   names   : records, strictly sorted by romset bytes:
//             { u8 length, romset bytes, u16 driver id, u8 dependency count,
//               count x { u8 kind (1 parent, 2 bios, 3 device), u32 index of that romset's record } }
// Many romsets share one driver, so the driver text is stored once and each romset keeps a number;
// a dependency points at another record, so its name is stored once too. Version 1 files (records
// without the dependency part) are still read. A file whose records are out of order or repeated,
// or whose dependencies point nowhere, is refused, since the lookup is a binary search.
//
// Once loaded the index is read only: any number of threads may call classify() and
// dependencies() at the same time.
struct Dependency {
    std::string name;  // the other romset, e.g. "neogeo"
    // parent: the set this one is a clone of; bios: a shared set further up (neogeo, pgm);
    // device: a device whose roms live in a zip of its own (namcoc76, qsound_hle).
    std::string kind;
};

class PlatformIndex {
public:
    // Reads lines of `<romset><TAB><driver source file>`; blank lines and `#` comments are skipped.
    // False (with `error`) when the file cannot be read or holds no entry.
    bool load_tsv(const std::string& path, std::string& error);

    // Same format, from memory (an embedded index, or a test). Returns entries added; adds nothing
    // to an index that holds a binary file.
    std::size_t load_text(const std::string& text);

    // The binary form. `load_binary` replaces whatever the index held; a damaged file is
    // rejected as a whole and leaves the index empty.
    bool load_binary(const std::string& path, std::string& error);
    bool load_binary_memory(const void* data, std::size_t size, std::string& error);

    // Picks the form by the first bytes of the file.
    bool load_file(const std::string& path, std::string& error);

    // Serializes to the binary form (version 2), dependencies included. Romsets are sorted; names
    // longer than 255 bytes are skipped, and so is a dependency on a romset the index does not
    // hold, or beyond 255 dependencies for one romset.
    std::string to_binary() const;
    bool save_binary(const std::string& path, std::string& error) const;

    // False when nothing was added: an empty or over long name, a romset already present, or an
    // index that holds a binary file (which is never edited in place; build a text index instead).
    bool add(const std::string& romset, const std::string& sourcefile);
    std::size_t size() const { return binary_ ? set_count_ : id_by_set_.size(); }

    // `name_or_path` may be a bare romset name or a path to its archive. The answer is a
    // precomputed entry owned by the index (valid while the index lives and is not reloaded);
    // an unknown romset gets a shared "unknown" entry.
    const Platform& classify(const std::string& name_or_path) const;

    // The other romsets this one needs to start, from names only: what a front end looks for
    // next to the game, in a bios folder or elsewhere in the collection before launching it.
    // Parents first, then bioses, then devices. Empty for an unknown romset or one that stands
    // alone. Never opens an archive.
    std::vector<Dependency> dependencies(const std::string& name_or_path) const;

    // Lines of `<romset><TAB><dependency><TAB><kind>` (kind: parent, bios or device), as written
    // by tools/build_dependency_index.py. Adds to what is loaded, binary index included; a
    // dependency already known for a romset is not added twice. Returns the lines added.
    std::size_t load_dependencies_text(const std::string& text);
    bool load_dependencies_tsv(const std::string& path, std::string& error);
    // Dependencies known in all, for every romset together.
    std::size_t dependency_count() const;

private:
    std::uint16_t intern(const std::string& sourcefile);
    bool find_id(const char* name, std::size_t length, std::uint16_t& id) const;
    bool find_record(const char* name, std::size_t length, std::size_t& record) const;
    std::string record_name(std::size_t index) const;

    std::vector<Platform> drivers_;                       // one per distinct driver file
    std::unordered_map<std::string, std::uint16_t> driver_ids_;
    std::unordered_map<std::string, std::uint16_t> id_by_set_;  // text form
    // Dependencies loaded as text (on a text index, or on top of a binary one): romset -> (kind, name).
    std::unordered_map<std::string, std::vector<std::pair<std::uint8_t, std::string>>> extra_deps_;

    bool binary_ = false;
    std::uint32_t version_ = 0;         // binary layout version of blob_
    std::vector<unsigned char> blob_;   // the whole binary file
    std::size_t offsets_at_ = 0;        // start of the offset table inside blob_
    std::size_t names_at_ = 0;          // start of the name block inside blob_
    std::size_t set_count_ = 0;
    std::size_t binary_deps_ = 0;       // dependencies stored in blob_
};

}  // namespace poniaident
