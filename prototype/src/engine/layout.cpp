// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/layout.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace poniaident {

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

// Only letters and digits, lowercase: "Mega-Drive", "megadrive" and "MEGADRIVE" meet here.
std::string squash(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return out;
}

bool has_file_named(const fs::path& folder, const std::string& wanted, int depth) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path path = it->path();
        std::error_code type_ec;
        if (it->is_directory(type_ec)) {
            if (depth > 0 && has_file_named(path, wanted, depth - 1)) return true;
        } else if (lower(path.filename().string()) == wanted) {
            return true;
        }
    }
    return false;
}

bool has_dir_named(const fs::path& folder, const std::string& wanted) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_directory(type_ec) && lower(it->path().filename().string()) == wanted) return true;
    }
    return false;
}

// Normalized folder key -> classification. Spellings that mean the same system share one key.
struct Entry {
    FolderKind kind;
    const char* system;
    const char* family;
};

const std::map<std::string, Entry>& folder_table() {
    static const std::map<std::string, Entry> table = [] {
        std::map<std::string, Entry> t;
        auto add = [&t](const char* name, FolderKind kind, const char* system, const char* family) {
            t[name] = Entry{kind, system, family};
        };
        // Folders that hold no games at all.
        for (const char* name : {"bios", "bezels", "bgm", "downloads", "savestates", "screenshots",
                                 "splash", "update", "backup", "lostdir", "android", "portsscripts"}) {
            add(name, FolderKind::infrastructure, "", "");
        }
        // Arcade systems whose romsets a dat describes.
        add("fbneo", FolderKind::arcade_dat, "fbneo", "fbneo");
        add("fba", FolderKind::arcade_dat, "fbneo", "fbneo");
        add("fbalpha", FolderKind::arcade_dat, "fbneo", "fbneo");
        add("mame", FolderKind::arcade_dat, "mame", "mame");
        add("mame2003", FolderKind::arcade_dat, "mame", "mame");
        add("mame2003plus", FolderKind::arcade_dat, "mame", "mame");
        add("mame2010", FolderKind::arcade_dat, "mame", "mame");
        add("cps1", FolderKind::arcade_dat, "cps1", "fbneo");
        add("cps2", FolderKind::arcade_dat, "cps2", "fbneo");
        add("cps3", FolderKind::arcade_dat, "cps3", "fbneo");
        add("capcom", FolderKind::arcade_dat, "capcom", "fbneo");
        add("neogeo", FolderKind::arcade_dat, "neogeo", "fbneo");
        add("pgm", FolderKind::arcade_dat, "pgm", "fbneo");
        add("pgm2", FolderKind::arcade_dat, "pgm2", "mame");
        // "arcade" says nothing about the core: the front end's default is not a fact here.
        add("arcade", FolderKind::arcade_open, "arcade", "");
        // Arcade-like systems with their own cores; not matched against the arcade dats.
        for (const char* name : {"naomi", "atomiswave", "daphne", "ikemen", "openbor"}) {
            add(name, FolderKind::other_system, name, "");
        }
        // Consoles, handhelds and computers: the system key is the normalized folder name, with
        // the common alternative spellings folded together.
        auto other = [&](const char* name, const char* system) {
            add(name, FolderKind::other_system, system, "");
        };
        other("snes", "snes"); other("sfc", "snes"); other("superfamicom", "snes");
        other("nes", "nes"); other("famicom", "nes"); other("fds", "fds");
        other("megadrive", "megadrive"); other("genesis", "megadrive"); other("md", "megadrive");
        other("megadrivejapan", "megadrive");
        other("mastersystem", "mastersystem"); other("sms", "mastersystem");
        other("gamegear", "gamegear"); other("gg", "gamegear");
        other("gb", "gb"); other("gbc", "gbc"); other("gba", "gba"); other("nds", "nds");
        other("n64", "n64"); other("psx", "psx"); other("psp", "psp"); other("pspminis", "psp");
        other("saturn", "saturn"); other("dreamcast", "dreamcast"); other("3do", "3do");
        other("sega32x", "sega32x"); other("32x", "sega32x"); other("segacd", "segacd");
        other("pcengine", "pcengine"); other("pce", "pcengine"); other("tg16", "pcengine");
        other("pcenginecd", "pcenginecd"); other("pcecd", "pcenginecd"); other("tg16cd", "pcenginecd");
        other("supergrafx", "supergrafx"); other("sgfx", "supergrafx");
        other("pcfx", "pcfx");
        other("sg1000", "sg1000"); other("sg", "sg1000"); other("sc3000", "sc3000");
        other("colecovision", "colecovision"); other("coleco", "colecovision"); other("cv", "colecovision");
        other("wonderswan", "wonderswan"); other("ws", "wonderswan");
        other("wonderswancolor", "wonderswancolor"); other("wsc", "wonderswancolor");
        other("ngp", "ngp"); other("ngpc", "ngpc"); other("neocd", "neocd");
        other("pico", "pico"); other("pico8", "pico8"); other("pokemini", "pokemini");
        other("odyssey", "odyssey2"); other("odyssey2", "odyssey2"); other("videopac", "odyssey2");
        other("atari2600", "atari2600"); other("atari5200", "atari5200"); other("atari7800", "atari7800");
        other("atari800", "atari800"); other("atarijaguar", "atarijaguar");
        other("atarilynx", "atarilynx"); other("atarist", "atarist");
        other("intellivision", "intellivision"); other("vectrex", "vectrex");
        other("virtualboy", "virtualboy"); other("supervision", "supervision");
        other("megaduck", "megaduck"); other("uzebox", "uzebox");
        other("gameandwatch", "gameandwatch"); other("gw", "gameandwatch");
        other("amiga", "amiga"); other("amigacd32", "amigacd32"); other("amstradcpc", "amstradcpc");
        other("amstradgx4000", "amstradgx4000"); other("apple", "apple2"); other("apple2", "apple2");
        other("c16", "c16"); other("c64", "c64"); other("c128", "c128"); other("vic20", "vic20");
        other("fmtownsux", "fmtowns"); other("msx", "msx"); other("msx2", "msx2");
        other("pc", "pc"); other("pc98", "pc98"); other("x1", "x1"); other("x68000", "x68000");
        other("zx81", "zx81"); other("zxspectrum", "zxspectrum");
        other("easyrpg", "easyrpg"); other("freej2me", "freej2me"); other("mplayer", "mplayer");
        other("ports", "ports"); other("scummvm", "scummvm"); other("solarus", "solarus");
        other("tic80", "tic80");
        return t;
    }();
    return table;
}

}  // namespace

const char* to_string(Layout value) {
    switch (value) {
        case Layout::pegasus: return "pegasus";
        case Layout::emuelec: return "emuelec";
        default: return "bare";
    }
}

Layout detect_layout(const std::string& root) {
    const fs::path base(root);
    if (has_file_named(base, "metadata.pegasus.txt", 3)) return Layout::pegasus;
    if (has_file_named(base, "gamelist.xml", 2)) return Layout::emuelec;
    if (has_dir_named(base, "bios") && has_dir_named(base, "savestates") && has_dir_named(base, "splash")) {
        return Layout::emuelec;
    }
    return Layout::bare;
}

FolderClass classify_folder(const std::string& folder_name) {
    FolderClass result;
    std::string key = squash(folder_name);
    if (key.empty()) return result;

    const std::map<std::string, Entry>& table = folder_table();
    auto lookup = [&table](const std::string& name) -> const Entry* {
        const auto it = table.find(name);
        return it == table.end() ? nullptr : &it->second;
    };

    const Entry* entry = lookup(key);
    // A trailing "h" marks a hack/translation variant of a system (nesh, gbh, genh...).
    if (!entry && key.size() > 2 && key.back() == 'h') entry = lookup(key.substr(0, key.size() - 1));
    // MSU-1 builds of a console are still that console.
    if (!entry) {
        const std::size_t msu = key.find("msu1");
        if (msu != std::string::npos && msu > 0) entry = lookup(key.substr(0, msu));
    }
    if (!entry) return result;

    result.kind = entry->kind;
    result.system = entry->system;
    result.dat_family = entry->family;
    return result;
}

LaunchCore core_from_launch(const std::string& launch) {
    LaunchCore result;
    const std::string text = lower(launch);
    if (text.empty()) return result;

    // The core name sits in "<name>_libretro" (the file name of the core library).
    std::string name;
    const std::size_t tag = text.find("_libretro");
    if (tag != std::string::npos) {
        std::size_t begin = tag;
        while (begin > 0) {
            const char c = text[begin - 1];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') {
                --begin;
            } else {
                break;
            }
        }
        name = text.substr(begin, tag - begin);
    }
    if (name.empty()) return result;

    const std::string key = squash(name);
    if (key.rfind("fbneo", 0) == 0 || key.rfind("fbalpha", 0) == 0 || key == "fba" ||
        key.rfind("finalburn", 0) == 0) {
        result.family = "fbneo";
        result.core = "fbneo";
    } else if (key == "mame2003plus") {
        result.family = "mame";
        result.core = "mame2003_plus";
    } else if (key == "mame" || key == "mamearcade") {
        // The current MAME core; the front end knows it as "mamearcade".
        result.family = "mame";
        result.core = "mamearcade";
    } else if (key.rfind("mame", 0) == 0 && key.size() == 8 &&
               std::all_of(key.begin() + 4, key.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
        // A year-versioned MAME core (mame2000, mame2003, mame2010, mame2015, mame2016...) is its
        // own core with its own romset version: keep the name, never promote it to full MAME.
        result.family = "mame";
        result.core = key;
    } else {
        result.family = "other";
        result.core = name;
    }
    return result;
}

bool read_pegasus_metadata(const std::string& path, std::vector<PegasusCollection>& out,
                           std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "cannot open " + path;
        return false;
    }

    std::vector<PegasusCollection> collections;
    PegasusCollection* collection = nullptr;
    PegasusGame* game = nullptr;
    std::string key;  // key of the entry a continuation line belongs to

    auto add_value = [&](const std::string& value) {
        if (value.empty()) return;
        if (game) {
            if (key == "file" || key == "files") {
                // A list written as "- name" keeps the name only.
                std::string file = value;
                if (file.size() > 2 && file[0] == '-' && std::isspace(static_cast<unsigned char>(file[1]))) {
                    file = trim(file.substr(1));
                }
                if (!file.empty()) game->files.push_back(file);
            }
            else if (key == "launch" || key == "command") {
                game->launch += (game->launch.empty() ? "" : " ") + value;
            } else if (key == "game") {
                game->title = value;
            }
        } else if (collection) {
            if (key == "launch" || key == "command") {
                collection->launch += (collection->launch.empty() ? "" : " ") + value;
            } else if (key == "collection") {
                collection->name = value;
            }
        }
    };

    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        if (trim(line).empty() || trim(line)[0] == '#') continue;

        if (std::isspace(static_cast<unsigned char>(line[0]))) {
            add_value(trim(line));  // continuation of the previous key
            continue;
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        key = lower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));

        if (key == "collection") {
            collections.emplace_back();
            collection = &collections.back();
            game = nullptr;
        } else if (key == "game") {
            if (!collection) {
                collections.emplace_back();
                collection = &collections.back();
            }
            collection->games.emplace_back();
            game = &collection->games.back();
        }
        add_value(value);
    }

    // The game's own launch wins; otherwise the collection's.
    for (PegasusCollection& c : collections) {
        const LaunchCore fallback = core_from_launch(c.launch);
        for (PegasusGame& g : c.games) {
            const LaunchCore own = core_from_launch(g.launch);
            g.declared = own.family.empty() ? fallback : own;
        }
        out.push_back(std::move(c));
    }
    return true;
}

}  // namespace poniaident
