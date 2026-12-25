// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// Every path the engine takes is a UTF-8 std::string. This walks each file the engine opens,
// lists or reports through folders and file names outside ASCII, the way real collections are
// named. On Windows it passes only when the executable runs with the UTF-8 code page (the
// manifest built in by CMake).
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "poniaident/declaration.h"
#include "poniaident/identify.h"
#include "poniaident/l3.h"
#include "poniaident/platform.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

std::uint32_t crc32(const std::string& data) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const unsigned char byte : data) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void put16(std::string& out, std::uint32_t v) {
    out += static_cast<char>(v & 0xFF);
    out += static_cast<char>((v >> 8) & 0xFF);
}

void put32(std::string& out, std::uint32_t v) {
    put16(out, v & 0xFFFF);
    put16(out, v >> 16);
}

// A stored (uncompressed) zip with the given members, written to a UTF-8 path.
bool write_zip(const std::string& path, const std::vector<std::pair<std::string, std::string>>& members) {
    std::string body;
    std::string central;
    for (const auto& member : members) {
        const std::uint32_t offset = static_cast<std::uint32_t>(body.size());
        const std::uint32_t crc = crc32(member.second);
        const std::uint32_t size = static_cast<std::uint32_t>(member.second.size());
        std::string common;
        put16(common, 20);  // version needed
        put16(common, 0);   // flags
        put16(common, 0);   // stored
        put16(common, 0);   // time
        put16(common, 0x21);  // date: 1980-01-01
        put32(common, crc);
        put32(common, size);
        put32(common, size);
        put16(common, static_cast<std::uint32_t>(member.first.size()));
        put16(common, 0);  // extra length

        put32(body, 0x04034b50u);
        body += common + member.first + member.second;

        put32(central, 0x02014b50u);
        put16(central, 20);  // version made by
        central += common;
        put16(central, 0);  // comment length
        put16(central, 0);  // disk
        put16(central, 0);  // internal attributes
        put32(central, 0);  // external attributes
        put32(central, offset);
        central += member.first;
    }
    std::string eocd;
    put32(eocd, 0x06054b50u);
    put16(eocd, 0);
    put16(eocd, 0);
    put16(eocd, static_cast<std::uint32_t>(members.size()));
    put16(eocd, static_cast<std::uint32_t>(members.size()));
    put32(eocd, static_cast<std::uint32_t>(central.size()));
    put32(eocd, static_cast<std::uint32_t>(body.size()));
    put16(eocd, 0);

    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) return false;
    const std::string all = body + central + eocd;
    const bool ok = std::fwrite(all.data(), 1, all.size(), file) == all.size();
    std::fclose(file);
    return ok;
}

bool write_text(const std::string& path, const std::string& text) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    std::fclose(file);
    return ok;
}

std::string hex8(std::uint32_t v) {
    char out[9];
    std::snprintf(out, sizeof out, "%08x", v);
    return out;
}

bool ends_with(const std::string& text, const std::string& tail) {
    return text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

}  // namespace

int main() {
    // Built as narrow UTF-8 strings, exactly as a front end passes them.
    const std::string base = fs::temp_directory_path().string() + "/poniaident_\xE7\xB5\xB1\xE4\xB8\x80\xE7\xA2\xBC";
    const std::string arcade = base + "/\xE8\xA1\x97\xE6\xA9\x9F";                       // arcade, in Chinese
    const std::string folder = arcade + "/\xE6\xA0\xBC\xE9\xAC\xA5 \xE9\x81\x8A\xE6\x88\xB2";  // a name with a space
    const std::string renamed = "\xE5\xBF\xAB\xE6\x89\x93\xE6\x97\x8B\xE9\xA2\xA8.zip";  // a Chinese file name
    std::error_code ec;
    fs::remove_all(fs::path(base), ec);
    fs::create_directories(fs::path(folder), ec);
    check(!ec && fs::is_directory(fs::path(folder)), "a Chinese folder can be created through a UTF-8 string");

    // A dat in a Chinese file name, and two archives of one set: one under the set name, one renamed.
    const std::string rom_a = "street-fighter-rom-a";
    const std::string rom_b = "street-fighter-rom-b";
    const std::string dat = base + "/\xE7\xAD\x94\xE6\xA1\x88.xml";
    check(write_text(dat, "<?xml version=\"1.0\"?>\n<mame>\n"
                          "  <machine name=\"sfa\" sourcefile=\"capcom/cps2.cpp\">\n"
                          "    <rom name=\"a.bin\" size=\"" + std::to_string(rom_a.size()) + "\" crc=\"" + hex8(crc32(rom_a)) + "\"/>\n"
                          "    <rom name=\"b.bin\" size=\"" + std::to_string(rom_b.size()) + "\" crc=\"" + hex8(crc32(rom_b)) + "\"/>\n"
                          "  </machine>\n</mame>\n"),
          "dat written");
    check(write_zip(folder + "/sfa.zip", {{"a.bin", rom_a}, {"b.bin", rom_b}}), "zip written in a Chinese folder");
    check(write_zip(folder + "/" + renamed, {{"a.bin", rom_a}, {"b.bin", rom_b}}), "zip with a Chinese name written");

    // L2: load the dat, identify one archive, scan the folder.
    poniaident::Identifier identifier;
    std::string error;
    check(identifier.load_dat(dat, error), "a dat with a Chinese file name loads");
    poniaident::Identification one;
    check(identifier.identify(folder + "/sfa.zip", one, error), "an archive in a Chinese folder is read");
    check(one.has_match() && one.candidates.front().set == "sfa", "and identified by content");
    check(!one.archive_hash.empty() && !one.candidates.front().crc_set_hash.empty(), "with both content keys");

    std::vector<poniaident::Identification> scanned;
    std::vector<std::string> errors;
    check(identifier.scan_folder(folder, scanned, errors), "a Chinese folder can be scanned");
    check(scanned.size() == 2 && errors.empty(), "both archives are found");
    bool renamed_seen = false;
    for (const poniaident::Identification& result : scanned) {
        if (ends_with(result.path, "/" + renamed) || ends_with(result.path, "\\" + renamed)) {
            renamed_seen = true;
            check(result.has_match() && result.candidates.front().set == "sfa", "the renamed copy is still sfa");
        }
    }
    check(renamed_seen, "the Chinese file name comes back as the same UTF-8 bytes");

    std::vector<poniaident::Identification> tree;
    errors.clear();
    check(identifier.scan_tree(base, tree, errors) && tree.size() == 2, "a tree under a Chinese root is walked");

    // L1: index files under Chinese names, text and binary.
    const std::string tsv = base + "/\xE7\xB4\xA2\xE5\xBC\x95.tsv";
    const std::string pidx = base + "/\xE7\xB4\xA2\xE5\xBC\x95.pidx";
    check(write_text(tsv, "sfa\tcapcom/cps2.cpp\n"), "index text written");
    poniaident::PlatformIndex index;
    check(index.load_tsv(tsv, error), "a text index with a Chinese name loads");
    check(index.save_binary(pidx, error), "a binary index is written to a Chinese name");
    poniaident::PlatformIndex packed;
    check(packed.load_file(pidx, error) && packed.classify(folder + "/" + renamed).bucket == "unknown",
          "the binary index loads back; a renamed file is looked up by its own name");
    check(packed.classify(folder + "/sfa.zip").bucket == "cps2", "a path through Chinese folders still finds the set");

    // L0: a Pegasus collection inside a Chinese folder, naming a Chinese file.
    check(write_text(folder + "/metadata.pegasus.txt",
                     "collection: \xE6\xA0\xBC\xE9\xAC\xA5\nlaunch: r -L cores/fbneo_libretro.dll {file.path}\n\n"
                     "game: SFA\nfile: " + renamed + "\n"),
          "pegasus metadata written");
    std::vector<poniaident::Declaration> declared;
    poniaident::PegasusDeclareSummary summary;
    check(poniaident::declare_pegasus(arcade, declared, summary, error), "a Pegasus root with a Chinese name is read");
    check(declared.size() == 1 && declared[0].core == "fbneo", "its declaration is found");
    check(!declared.empty() && ends_with(declared[0].game, renamed), "the game path keeps the Chinese file name");
    check(summary.problems.empty(), "no problem reported");

    // L0 table and L3 results under Chinese names.
    const std::string table = base + "/\xE7\xB3\xBB\xE7\xB5\xB1.tsv";
    check(write_text(table, "v1\tarcade\t0\tlibretro\tlibretro\tfbneo\t1\n"), "system table written");
    poniaident::EmuelecTable emuelec;
    check(emuelec.load_tsv(table, error), "an EmuELEC table with a Chinese name loads");
    const std::string results = base + "/\xE7\xB5\x90\xE6\x9E\x9C.tsv";
    check(write_text(results, "romset\tcrc_set_hash\thash_algo\tcore\tusers\tinstalls\tok_ratio\ttrusted\n"
                              "sfa\t" + one.candidates.front().crc_set_hash + "\t" + poniaident::kSetHashAlgo +
                              "\tfbneo\t3\t3\t1.0\t1\n"),
          "L3 results written");
    poniaident::L3Results l3;
    check(l3.load_tsv(results, error), "L3 results with a Chinese name load");

    fs::remove_all(fs::path(base), ec);
    if (failures == 0) std::printf("unicode_path_test: ok\n");
    return failures == 0 ? 0 : 1;
}
