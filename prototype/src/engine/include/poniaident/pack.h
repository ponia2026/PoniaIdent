// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// An answer pack is the compact, offline form of one or more dats: every set with its
// parent, rating and rom list (name, size, crc32), nothing else. It is built once, on a
// machine that has the dats, and the engine then needs neither the dats nor a network.
//
// One pack file holds several sources, one per core the sets belong to (fbneo, mame2003_plus,
// mame2010, ...). The layout is little endian with a shared string table; it carries a
// version number, and a reader refuses a file it does not understand instead of guessing.
struct PackSource {
    std::string core;   // the core this dat describes ("fbneo", "mame2010", ...)
    std::string label;  // where it came from: the dat file name
    std::vector<SetDef> sets;
};

// Reads the dats and writes one pack. The core of each source comes from the dat's file name,
// exactly as it does when a dat is loaded directly. Fills sets_written with the total.
bool build_pack(const std::vector<std::string>& dat_paths, const std::string& out_path,
                std::size_t& sets_written, std::string& err);

bool write_pack(const std::string& path, const std::vector<PackSource>& sources, std::string& err);
bool read_pack(const std::string& path, std::vector<PackSource>& out, std::string& err);

// The same, from a buffer that is already in memory: a pack embedded in the program (a Qt
// resource, a linked-in array) needs no file. The buffer is only read during the call.
bool read_pack_memory(const void* buffer, std::size_t length, std::vector<PackSource>& out,
                      std::string& err);

}  // namespace poniaident
