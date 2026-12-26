// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// L0: what Pegasus and EmuELEC say the core should be, and how far each answer can be trusted.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "poniaident/declaration.h"
#include "poniaident/layout.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

const poniaident::Declaration* find(const std::vector<poniaident::Declaration>& list, const std::string& system,
                                    const std::string& game = std::string()) {
    for (const poniaident::Declaration& d : list) {
        if (d.system == system && d.game == game) return &d;
    }
    return nullptr;
}

// tag, system, emulator index, emulator, kind, core, default
std::string row(const char* tag, const char* system, int index, const char* emulator, const char* core, bool def) {
    return std::string(tag) + "\t" + system + "\t" + std::to_string(index) + "\t" + emulator + "\t" +
           (std::string(emulator) == "libretro" ? "libretro" : "standalone") + "\t" + core + "\t" + (def ? "1" : "0") + "\n";
}

}  // namespace

int main() {
    // ---- Pegasus ----
    const fs::path root = fs::temp_directory_path() / "poniaident_declaration_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "Roms");
    {
        std::ofstream(root / "Roms" / "a.zip") << "x";
        std::ofstream meta(root / "Roms" / "metadata.pegasus.txt");
        meta << "collection: P\n"
                "launch: r -L cores/fbneo_libretro.dll {file.path}\n"
                "\n"
                "game: Collection Level\n"
                "file: a.zip\n"
                "\n"
                "game: Game Level\n"
                "file: b.zip\n"
                "launch: r -L cores/mame2003_plus_libretro.dll {file.path}\n"
                "\n"
                "game: Listed Files\n"
                "files:\n"
                "  - d1.zip\n"
                "  - d2.zip\n"
                "launch: r -L cores/mame2016_libretro.so {file.path}\n"
                "\n"
                "collection: Q\n"
                "\n"
                "game: Nothing\n"
                "file: c.zip\n";
    }
    std::vector<poniaident::Declaration> declared;
    poniaident::PegasusDeclareSummary summary;
    std::string error;
    check(poniaident::declare_pegasus(root.string(), declared, summary, error), "pegasus reads");
    check(summary.games == 4 && summary.declared == 3 && summary.undeclared == 1, "pegasus summary counts");
    check(summary.complete && summary.problems.empty() && summary.unreadable == 0, "a clean read reports no problem");
    const poniaident::Declaration* listed = find(declared, "P", "Roms/d2.zip");
    check(listed && listed->core == "mame2016", "a \"- name\" list item is a file, and mame2016 keeps its own name");
    check(find(declared, "P", "Roms/- d1.zip") == nullptr, "the list marker is not part of the file name");

    // Year-versioned MAME cores keep their names; only the current core is full MAME.
    check(poniaident::core_from_launch("-L mame2003_libretro.so").core == "mame2003", "mame2003 is its own core");
    check(poniaident::core_from_launch("-L mame2003_libretro.so").family == "mame", "mame2003 is MAME family");
    check(poniaident::core_from_launch("-L mame2015_libretro.so").core == "mame2015", "mame2015 is not full MAME");
    check(poniaident::core_from_launch("-L mame_libretro.so").core == "mamearcade", "current MAME is mamearcade");
    check(poniaident::core_from_launch("-L mame2003_plus_libretro.so").core == "mame2003_plus", "plus stays plus");
    const poniaident::Declaration* col = find(declared, "P", "Roms/a.zip");
    const poniaident::Declaration* own = find(declared, "P", "Roms/b.zip");
    check(col && col->core == "fbneo" && col->source == "pegasus-collection" && col->confidence == "high",
          "collection launch is declared with high confidence");
    check(own && own->core == "mame2003_plus" && own->source == "pegasus-game", "game launch wins over the collection");
    check(find(declared, "Q", "Roms/c.zip") == nullptr, "a game with no launch declares nothing");

    // ---- EmuELEC fingerprint ----
    // Old release: no pgm2. New release: adds pgm2 and ikemen. mame lists a standalone default.
    std::string table_text;
    for (const char* tag : {"v1", "v2"}) {
        table_text += row(tag, "arcade", 0, "AdvanceMame", "AdvanceMame", false);
        table_text += row(tag, "arcade", 1, "libretro", "mame2003_plus", true);
        table_text += row(tag, "arcade", 1, "libretro", "fbneo", false);
        table_text += row(tag, "nes", 0, "libretro", "fceumm", true);
    }
    table_text += row("v2", "pgm2", 0, "libretro", "mame", true);
    table_text += row("v2", "ikemen", 0, "libretro", "ikemen_core", true);
    table_text += row("v2", "mame", 0, "AdvanceMame", "AdvanceMame", true);
    table_text += row("v2", "mame", 1, "libretro", "mame2003_plus", false);
    table_text += row("v1", "mame", 0, "AdvanceMame", "AdvanceMame", true);
    table_text += row("v1", "mame", 1, "libretro", "mame2003_plus", false);

    poniaident::EmuelecTable table;
    check(table.load_text(table_text) > 0, "table loads");
    check(table.tags().size() == 2, "table has two releases");

    {
        // pgm2 exists only in v2, so a drive that has it cannot be v1.
        const poniaident::EmuelecResult r = poniaident::rank_emuelec({"arcade", "pgm2", "nes", "mame", "bios", "myrom"}, table);
        check(r.version_tag == "v2" && r.confidence == "medium", "a system only the newer release has picks that release");
        check(r.ignored.size() == 2, "folders that are no system are ignored");
        const poniaident::Declaration* pgm2 = find(r.declarations, "pgm2");
        check(pgm2 && pgm2->core == "mame" && !pgm2->ambiguous && pgm2->confidence == "medium",
              "a single libretro core is a plain answer");
        const poniaident::Declaration* arcade = find(r.declarations, "arcade");
        check(arcade && arcade->core == "mame2003_plus" && arcade->ambiguous && arcade->candidates.size() == 2,
              "standalone first plus a libretro default is ambiguous but keeps the nominal default first");
        const poniaident::Declaration* mame = find(r.declarations, "mame");
        check(mame && mame->core.empty() && mame->ambiguous && mame->candidates.size() == 1,
              "default on a standalone emulator leaves no single core");
    }
    {
        // Nothing separates the releases: report the tie, keep only what both agree on.
        const poniaident::EmuelecResult r = poniaident::rank_emuelec({"arcade", "nes"}, table);
        check(r.tied_tags.size() == 2 || r.version_tag == "v1", "tie or best release reported");
        check(r.confidence == (r.tied_tags.size() == 1 ? "medium" : "low"), "a tie lowers confidence");
    }
    {
        // A system with no core of its own (ports runs scripts) still names a release folder.
        poniaident::EmuelecTable with_ports;
        with_ports.load_text(table_text + "v1\tports\t-1\t\tnone\t\t0\n");
        const poniaident::EmuelecResult r = poniaident::rank_emuelec({"arcade", "nes", "mame", "ports"}, with_ports);
        check(r.version_tag == "v1" && r.ignored.empty(), "a coreless system counts in the fingerprint");
        const poniaident::Declaration* ports = find(r.declarations, "ports");
        check(ports && ports->core.empty() && ports->candidates.empty() && !ports->ambiguous,
              "a coreless system declares no core");
    }
    {
        const poniaident::EmuelecResult r = poniaident::rank_emuelec({"bios", "zzz"}, table);
        check(r.version_tag.empty() && r.declarations.empty(), "no known system folder, no answer");
    }

    // ---- EmuELEC gamelist override ----
    const fs::path drive = fs::temp_directory_path() / "poniaident_declaration_emuelec";
    fs::remove_all(drive, ec);
    fs::create_directories(drive / "arcade");
    fs::create_directories(drive / "nes");
    {
        std::ofstream list(drive / "arcade" / "gamelist.xml");
        list << "<gameList><game><path>./sf2.zip</path><name>SF2</name><core>fbneo</core></game>"
                "<game/>"
                "<game id=\"7\" source=\"x\">\n  <path>./ffight.zip</path>\n  <core>mame2010</core>\n</game>"
                "<game><path>./other.zip</path></game>"
                "<game><path>./Tom &amp; Jerry &#40;J&#x29;.zip</path><core>&lt;fbneo&gt;</core></game>"
                "<game><path><![CDATA[./a&b.zip]]></path><core>mame2003_plus</core></game></gameList>";
    }
    poniaident::EmuelecResult result;
    check(poniaident::declare_emuelec(drive.string(), table, result, error), "emuelec drive reads");
    const poniaident::Declaration* override_entry = find(result.declarations, "arcade", "arcade/sf2.zip");
    check(override_entry && override_entry->core == "fbneo" && override_entry->confidence == "high" &&
              override_entry->source == "gamelist",
          "a per-game core in gamelist.xml is a high confidence statement");
    check(find(result.declarations, "arcade", "arcade/other.zip") == nullptr, "a game without <core> adds nothing");
    const poniaident::Declaration* with_attributes = find(result.declarations, "arcade", "arcade/ffight.zip");
    check(with_attributes && with_attributes->core == "mame2010",
          "a <game> tag with attributes, after an empty <game/>, is still read");
    const poniaident::Declaration* escaped = find(result.declarations, "arcade", "arcade/Tom & Jerry (J).zip");
    check(escaped && escaped->core == "<fbneo>", "entities in <path> and <core> are decoded");
    const poniaident::Declaration* cdata = find(result.declarations, "arcade", "arcade/a&b.zip");
    check(cdata && cdata->core == "mame2003_plus", "a CDATA path is read as written");
    check(poniaident::xml_text("a &unknown; b & c") == "a &unknown; b & c", "what is not an entity is kept");
    check(poniaident::xml_text("&#x4E2D;&#25991;") == "\xE4\xB8\xAD\xE6\x96\x87", "numeric references become UTF-8");
    check(result.problems.empty(), "readable gamelists report no problem");
    check(find(result.declarations, "nes") != nullptr, "system level answers are kept next to overrides");

    fs::remove_all(root, ec);
    fs::remove_all(drive, ec);
    if (failures == 0) std::printf("declaration_test: ok\n");
    return failures == 0 ? 0 : 1;
}
