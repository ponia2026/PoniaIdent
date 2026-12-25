// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "core_rules.h"

#include "poniaident/messages.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>

namespace poniaident {
namespace {

struct DriverFamily {
    const char* driver;  // MAME driver file stem, lowercase, without the .c
    const char* system;
};

// The dat gives the driver file every set was built by ("cps2.c", "neodrvr.c"). Mapping it
// to a hardware family is a lookup with no guessing involved; anything missing falls back to
// the driver stem, which is still accurate, just less friendly to read.
const DriverFamily kDriverFamilies[] = {
    // Capcom
    {"cps1", "cps1"}, {"cps2", "cps2"}, {"cps3", "cps3"}, {"cps3boot", "cps3"},
    {"zn", "zn"}, {"zn1", "zn"}, {"coh3002c", "zn"}, {"ataxx", "ataxx"}, {"galds", "sega-galds"},
    {"crystal", "crystal-system"}, {"tatsumi", "tatsumi"},
    {"capcom", "pre-cps"}, {"mitchell", "mitchell"},
    // SNK
    {"neodrvr", "neogeo"}, {"neogeo", "neogeo"}, {"snk", "snk"}, {"hal21", "snk"},
    {"alpha68k", "alpha68k"}, {"prehisle", "snk"},
    // IGS
    {"pgm", "pgm"}, {"pgm2", "pgm2"},
    // CAVE / Raizing / Psikyo / Toaplan
    {"cave", "cave"}, {"toaplan1", "toaplan"}, {"toaplan2", "toaplan"},
    {"psikyo", "psikyo"}, {"psikyosh", "psikyo"}, {"raizing", "raizing"},
    // Taito
    {"taito_f2", "taito-f2"}, {"taito_f3", "taito-f3"}, {"taito_b", "taito-b"},
    {"taito_l", "taito-l"}, {"taito_x", "taito-x"}, {"taito_o", "taito-o"},
    {"taito_h", "taito-h"}, {"taito_z", "taito-z"}, {"taitosj", "taito-sj"},
    {"taitogn", "taito-gnet"}, {"tnzs", "taito-tnzs"}, {"cchip", "taito-cchip"},
    {"seta", "seta"}, {"seibuspi", "seibu-spi"}, {"seibuc1", "seibu"},
    // Konami
    {"konamigx", "konami-gx"}, {"konamigv", "konami-gv"}, {"konamim2", "konami-m2"},
    {"tmnt", "konami"}, {"xexex", "konami"}, {"parodius", "konami"}, {"mystwarr", "konami"},
    {"viper", "konami-viper"}, {"gticlub", "konami-gti"}, {"nwk", "konami"},
    {"konicdev", "konami"}, {"hornet", "konami-hornet"},
    // Sega
    {"system1", "sega-system1"}, {"system2", "sega-system2"},
    {"sys1", "sega-system1"}, {"sys2", "sega-system2"}, {"sys16a", "sega-system16"},
    {"sys16b", "sega-system16"}, {"sys18", "sega-system18"}, {"sys24", "sega-system24"},
    {"sys32", "sega-system32"}, {"invaders", "invaders"}, {"kyugo", "kyugo"},
    {"segas16a", "sega-system16"}, {"segas16b", "sega-system16"}, {"segas18", "sega-system18"},
    {"segas24", "sega-system24"}, {"segaic24", "sega-system24"}, {"segas32", "sega-system32"},
    {"segac2", "sega-system-c2"}, {"segaxbd", "sega-x-board"}, {"segaorun", "sega-outrun"},
    {"megatech", "sega-megatech"}, {"model1", "sega-model1"}, {"model2", "sega-model2"},
    {"model3", "sega-model3"}, {"naomi", "sega-naomi"}, {"stv", "sega-stv"},
    {"dreamcast", "dreamcast"}, {"megadriv", "megadrive"}, {"genesis", "genesis"},
    {"saturn", "saturn"}, {"32x", "32x"},
    // Namco
    {"namcos1", "namco-system1"}, {"namcos2", "namco-system2"}, {"namcos11", "namco-system11"},
    {"namcos12", "namco-system12"}, {"namcos21", "namco-system21"}, {"namcos22", "namco-system22"},
    {"namcos23", "namco-system23"}, {"namcona1", "namco-na1"}, {"namconb1", "namco-nb1"},
    {"namcond1", "namco-nd1"}, {"namcops2", "namco-system256"}, {"galaga", "galaga"},
    {"pacman", "pacman"}, {"polepos", "namco-poleposition"},
    // Irem
    {"m10", "irem-m10"}, {"m52", "irem-m52"}, {"m57", "irem-m57"}, {"m62", "irem-m62"},
    {"m72", "irem-m72"}, {"m90", "irem-m90"}, {"m92", "irem-m92"}, {"m107", "irem-m107"},
    // Data East
    {"decocass", "data-east-cassette"}, {"deco32", "data-east-deco32"},
    {"deco156", "data-east-deco156"}, {"deco16ic", "data-east-deco16"},
    {"ddec", "data-east"}, {"cninja", "data-east"},
    // Jaleco / Nichibutsu / Technos / Video System
    {"megasys1", "jaleco-megasys1"}, {"nmk16", "nmk16"}, {"nmk004", "nmk"},
    {"technos", "technos"}, {"vsystem", "video-system"}, {"nss", "nintendo-super-system"},
    // Western arcade
    {"williams", "williams"}, {"mcr", "midway-mcr"}, {"midyunit", "midway-y-unit"},
    {"midwunit", "midway-w-unit"}, {"midxunit", "midway-x-unit"}, {"mcr3", "midway-mcr3"},
    {"itech8", "irem-itech8"}, {"itech32", "irem-itech32"}, {"atarijsa", "atari"},
    {"atarisy1", "atari-system1"}, {"atarisy2", "atari-system2"}, {"atarig1", "atari-g1"},
    {"atarig42", "atari-g42"}, {"atarigt", "atari-gt"}, {"harddriv", "atari-harddrivin"},
    {"galaxy2k", "atari"}, {"balsente", "balsente"}, {"cinemat", "cinematronics"},
    {"gottlieb", "gottlieb"}, {"stern", "stern"}, {"exidy", "exidy"},
    // 8 bit era
    {"8080bw", "midway-8080"}, {"galaxian", "galaxian"}, {"galdrvr", "galaxian"},
    {"dkong", "donkey-kong"}, {"cclimber", "cclimber"}, {"vicdual", "sega-vicdual"},
    {"vicxdual", "sega-vicdual"}, {"mw8080bw", "midway-8080"}, {"vicdouble", "sega-vicdual"},
    // Mahjong / fruit machines / gambling
    {"nbmj8688", "mahjong"}, {"nbmj8891", "mahjong"}, {"nbmj8991", "mahjong"},
    {"nbmj9195", "mahjong"}, {"nbmjdrv", "mahjong"}, {"ddenlovr", "mahjong"},
    {"royalmah", "mahjong"}, {"mpu4drvr", "mpu4"}, {"bfm_sc2", "bfm-sc2"},
    {"goldstar", "goldstar"}, {"funworld", "funworld"}, {"calomega", "calomega"},
    {"norautp", "noraut"}, {"goldnpkr", "poker"}, {"merit", "merit"},
    {"dynax", "dynax"}, {"multfish", "multifish"}, {"photoply", "photo-play"},
    // Handheld / console hardware inside MAME
    {"snes", "snes"}, {"nes", "nes"}, {"n64", "n64"}, {"psx", "ps1"}, {"ps2", "ps2"},
    {"gba", "gba"}, {"gameboy", "gameboy"}, {"pce", "pc-engine"}, {"coleco", "colecovision"},
    {"intv", "intellivision"}, {"astrocde", "astrocade"}, {"apple2", "apple2"},
    {"c64", "c64"}, {"msx", "msx"}, {"spectrum", "zx-spectrum"}, {"x68k", "x68000"},
    {"megadriv", "megadrive"}, {"sc3000", "sc3000"}, {"ti99_4a", "ti99"},
};

std::string to_lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// "cps2.c" -> "cps2"; "capcom/cps1.cpp" -> "cps1"; "" -> "".
std::string driver_stem(const std::string& sourcefile) {
    std::string text = to_lower(sourcefile);
    const std::size_t slash = text.find_last_of("/\\");
    if (slash != std::string::npos) text = text.substr(slash + 1);
    for (const char* ext : {".cpp", ".cxx", ".cc", ".c"}) {
        const std::string suffix(ext);
        if (text.size() > suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0) {
            text.resize(text.size() - suffix.size());
            break;
        }
    }
    // FBNeo prefixes every driver with "d_" (pgm/d_pgm.cpp) and drops the underscores MAME
    // uses inside the name (d_taitof3.cpp is MAME's taito_f3.c), so both facts are normalised
    // away before the table is consulted.
    if (text.size() > 2 && text[0] == 'd' && text[1] == '_') text = text.substr(2);
    return text;
}

// Case and separator insensitive form used for table lookups only.
std::string normalize_key(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c == '_' || c == '-' || c == ' ') continue;
        out.push_back(c);
    }
    return out;
}

std::string file_stem_lower(const std::string& path) {
    std::string text = to_lower(path);
    const std::size_t slash = text.find_last_of("/\\");
    if (slash != std::string::npos) text = text.substr(slash + 1);
    const std::size_t dot = text.find_last_of('.');
    if (dot != std::string::npos && dot > 0) text.resize(dot);
    return text;
}

}  // namespace

std::string core_from_dat_path(const std::string& dat_path) {
    const std::string stem = file_stem_lower(dat_path);
    if (stem.empty()) return "unknown";

    // Longest names first: "mame2003_plus" must not be read as "mame2003".
    struct Known {
        const char* needle;
        const char* core;
    };
    const Known known[] = {
        {"mame2003_plus", "mame2003_plus"}, {"mame2003-plus", "mame2003_plus"},
        {"mame2003", "mame2003"}, {"mame2010", "mame2010"}, {"mame2014", "mame2014"},
        {"mame2016", "mame2016"}, {"mame2000", "mame2000"}, {"mame2009", "mame2009"},
        {"fbneo", "fbneo"}, {"fbalpha", "fbalpha2012"}, {"finalburn", "fbneo"},
        // A dat simply called "mame" is the current MAME's own list; the core that runs it is
        // the full MAME core, which the front end knows as "mamearcade".
        {"mame", "mamearcade"},
    };
    for (const Known& entry : known) {
        if (stem.find(entry.needle) != std::string::npos) return entry.core;
    }
    return stem;
}

std::string dat_family(const std::string& dat_core) {
    if (dat_core.rfind("mame", 0) == 0) return "mame";
    if (dat_core == "fbneo" || dat_core.rfind("fba", 0) == 0) return "fbneo";
    return dat_core;
}

std::string system_from_driver(const std::string& sourcefile) {
    const std::string driver = driver_stem(sourcefile);
    if (driver.empty()) return "";
    // Built once: the table is looked up for every driver of an index, thousands of times.
    // The first entry for a key wins, as the linear search it replaces did.
    static const std::unordered_map<std::string, const char*> by_key = [] {
        std::unordered_map<std::string, const char*> map;
        for (const DriverFamily& family : kDriverFamilies) map.emplace(normalize_key(family.driver), family.system);
        return map;
    }();
    const auto it = by_key.find(normalize_key(driver));
    return it == by_key.end() ? driver : std::string(it->second);
}

CoreSuggestion suggest_core(const std::string& driver, const std::string& driver_from,
                            const std::string& dat_core) {
    CoreSuggestion suggestion;
    suggestion.system = system_from_driver(driver);
    suggestion.core = dat_core;

    const std::string stem = driver_stem(driver);
    const bool named_family = !suggestion.system.empty() && suggestion.system != stem;

    if (driver.empty()) {
        suggestion.message = make_message("matched_dat_no_driver", {dat_core});
    } else if (!driver_from.empty()) {
        suggestion.message = make_message("matched_dat_driver_from", {dat_core, stem, driver_from});
    } else if (named_family) {
        suggestion.message = make_message("matched_dat_family", {dat_core, suggestion.system});
    } else {
        suggestion.message = make_message("matched_dat_driver", {dat_core, stem});
    }
    suggestion.reason = render_english(suggestion.message);
    return suggestion;
}

}  // namespace poniaident
