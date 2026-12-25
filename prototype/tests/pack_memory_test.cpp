// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
//
// A pack that is already in memory (an embedded resource) must load exactly like the file, and
// a damaged buffer must be refused without reading past its end.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <poniaident/identify.h>
#include <poniaident/pack.h>

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (condition) {
        std::printf("  ok    %s\n", what);
    } else {
        std::printf("  FAIL  %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "poniaident_pack_memory_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);

    const fs::path dat = dir / "fbneo.dat";
    {
        std::ofstream out(dat);
        out << "<?xml version=\"1.0\"?>\n<datafile>\n"
               "  <game name=\"alpha\"><description>Alpha Game</description>\n"
               "    <rom name=\"a1.bin\" size=\"4\" crc=\"01020304\"/>\n"
               "    <rom name=\"a2.bin\" size=\"8\" crc=\"0a0b0c0d\"/></game>\n"
               "  <game name=\"beta\" cloneof=\"alpha\"><description>Beta Game</description>\n"
               "    <rom name=\"b1.bin\" size=\"2\" crc=\"11121314\"/></game>\n"
               "</datafile>\n";
    }
    const fs::path pack = dir / "t.pidb";
    std::size_t written = 0;
    std::string err;
    check(poniaident::build_pack({dat.string()}, pack.string(), written, err) && written == 2,
          "build_pack writes the two sets");

    // Read and close at once: Windows cannot delete a file that is still open.
    std::vector<char> bytes;
    {
        std::ifstream in(pack, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    check(bytes.size() > 16, "the pack file is not empty");

    {
        poniaident::Identifier from_file;
        poniaident::Identifier from_memory;
        std::string e1, e2;
        check(from_file.load_pack(pack.string(), e1), "load_pack from the file");
        check(from_memory.load_pack_memory(bytes.data(), bytes.size(), e2), "load_pack_memory from the buffer");
        check(from_file.set_count() == from_memory.set_count() && from_memory.set_count() == 2,
              "both see the same two sets");
        check(from_memory.dats().size() == 1 && from_memory.dats()[0] == "fbneo", "the source core name survives");
    }

    // Every proper prefix of a pack is damaged: each must be refused, none may crash.
    std::size_t refused = 0, tried = 0;
    for (std::size_t length = 0; length < bytes.size(); length += (length < 64 ? 1 : 7)) {
        poniaident::Identifier probe;
        std::string e;
        ++tried;
        if (!probe.load_pack_memory(bytes.data(), length, e)) ++refused;
    }
    check(tried > 0 && refused == tried, "every truncated buffer is refused");

    {
        std::vector<char> bad = bytes;
        bad[0] = 'X';
        poniaident::Identifier probe;
        std::string e;
        check(!probe.load_pack_memory(bad.data(), bad.size(), e), "a wrong magic is refused");
        bad = bytes;
        bad[4] = 99;  // format version
        check(!probe.load_pack_memory(bad.data(), bad.size(), e), "an unknown format version is refused");
        check(!probe.load_pack_memory(nullptr, 100, e), "a null buffer is refused");
    }

    fs::remove_all(dir, ec);
    std::printf("failures: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
