// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/declaration.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "poniaident/layout.h"

namespace fs = std::filesystem;

namespace poniaident {

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t begin = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', begin);
        if (tab == std::string::npos) {
            parts.push_back(line.substr(begin));
            return parts;
        }
        parts.push_back(line.substr(begin, tab - begin));
        begin = tab + 1;
    }
}

std::string read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

// Text between <tag ...> and </tag> starting at `from`; empty when absent. The opening tag may
// carry attributes (<game id="1">). `next` receives the position after the closing tag and is
// left alone when no complete element is found.
std::string between(const std::string& text, const std::string& tag, std::size_t from, std::size_t& next) {
    const std::string open = "<" + tag;
    const std::string close = "</" + tag + ">";
    std::size_t begin = text.find(open, from);
    while (begin != std::string::npos) {
        const std::size_t after = begin + open.size();
        const bool is_tag =
            after < text.size() && (text[after] == '>' || text[after] == '/' ||
                                    std::isspace(static_cast<unsigned char>(text[after])));
        if (!is_tag) {  // <gameList> is not <game>
            begin = text.find(open, after);
            continue;
        }
        const std::size_t content = text.find('>', after);
        if (content == std::string::npos) return std::string();
        if (text[content - 1] == '/') {  // <game/> has no content; look further
            begin = text.find(open, content + 1);
            continue;
        }
        const std::size_t end = text.find(close, content + 1);
        if (end == std::string::npos) return std::string();
        next = end + close.size();
        return text.substr(content + 1, end - content - 1);
    }
    return std::string();
}

// A game's path as reported: relative to the root when it lies inside it, else the full path.
// Never empty, because an empty game means "the whole system".
std::string game_path(const fs::path& full, const std::string& root) {
    std::error_code ec;
    const std::string relative = fs::relative(full, root, ec).generic_string();
    if (ec || relative.empty() || relative == "." || relative.rfind("..", 0) == 0) return full.generic_string();
    return relative;
}

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

// Appends a code point as UTF-8.
void append_utf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

}  // namespace

std::string xml_text(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        if (text.compare(i, 9, "<![CDATA[") == 0) {
            const std::size_t end = text.find("]]>", i + 9);
            if (end != std::string::npos) {
                out += text.substr(i + 9, end - i - 9);
                i = end + 3;
                continue;
            }
        }
        if (text[i] != '&') {
            out += text[i++];
            continue;
        }
        const std::size_t semi = text.find(';', i + 1);
        if (semi == std::string::npos || semi - i > 12) {
            out += text[i++];
            continue;
        }
        const std::string name = text.substr(i + 1, semi - i - 1);
        bool known = true;
        if (name == "amp") out += '&';
        else if (name == "lt") out += '<';
        else if (name == "gt") out += '>';
        else if (name == "quot") out += '"';
        else if (name == "apos") out += '\'';
        else if (name.size() > 1 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            const std::string digits = name.substr(hex ? 2 : 1);
            char* stop = nullptr;
            const unsigned long cp = std::strtoul(digits.c_str(), &stop, hex ? 16 : 10);
            if (digits.empty() || *stop != '\0' || cp == 0 || cp > 0x10FFFF) known = false;
            else append_utf8(out, cp);
        } else {
            known = false;
        }
        if (!known) {
            out += text[i++];  // not an entity: kept as written
            continue;
        }
        i = semi + 1;
    }
    return out;
}

// ---- Pegasus ---------------------------------------------------------------------------------

bool declare_pegasus(const std::string& root, std::vector<Declaration>& out, PegasusDeclareSummary& summary,
                     std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        error = "not a folder: " + root;
        return false;
    }
    summary = PegasusDeclareSummary();
    std::size_t files_seen = 0;

    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end{};
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (!it->is_regular_file(type_ec)) continue;
        if (it->path().filename().string() != "metadata.pegasus.txt") continue;

        std::vector<PegasusCollection> collections;
        std::string read_error;
        if (!read_pegasus_metadata(it->path().string(), collections, read_error)) {
            ++summary.unreadable;
            summary.problems.push_back(read_error);
            continue;
        }
        ++files_seen;
        const fs::path base = it->path().parent_path();

        for (const PegasusCollection& collection : collections) {
            for (const PegasusGame& game : collection.games) {
                ++summary.games;
                if (game.declared.core.empty()) {
                    ++summary.undeclared;
                    continue;
                }
                ++summary.declared;
                for (const std::string& file : game.files) {
                    const fs::path full = fs::path(file).is_absolute() ? fs::path(file) : base / file;
                    Declaration entry;
                    entry.system = collection.name;
                    entry.game = game_path(full, root);
                    entry.core = game.declared.core;
                    entry.source = game.launch.empty() ? "pegasus-collection" : "pegasus-game";
                    entry.confidence = "high";
                    out.push_back(std::move(entry));
                }
            }
        }
    }
    if (ec) {
        // The walk stopped early: what was read is still returned, but it is not the whole tree.
        summary.complete = false;
        summary.problems.push_back("folder walk stopped: " + ec.message());
    }
    if (files_seen == 0) {
        error = summary.unreadable ? "no readable metadata.pegasus.txt found" : "no metadata.pegasus.txt found";
        return false;
    }
    return true;
}

// ---- EmuELEC table ---------------------------------------------------------------------------

std::size_t EmuelecTable::load_text(const std::string& text) {
    std::size_t rows = 0;
    std::istringstream stream(text);
    std::string line;
    std::map<std::string, std::size_t> release_at;
    std::map<std::pair<std::size_t, std::string>, std::size_t> system_at;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> f = split_tabs(line);
        if (f.size() < 7) continue;

        std::size_t r;
        const auto rit = release_at.find(f[0]);
        if (rit == release_at.end()) {
            r = releases_.size();
            release_at[f[0]] = r;
            tag_order_.push_back(f[0]);
            releases_.push_back({f[0], {}});
        } else {
            r = rit->second;
        }
        auto& systems = releases_[r].second;
        std::size_t s;
        const auto sit = system_at.find({r, f[1]});
        if (sit == system_at.end()) {
            s = systems.size();
            system_at[{r, f[1]}] = s;
            systems.push_back({f[1], System()});
        } else {
            s = sit->second;
        }
        ++rows;
        if (f[5].empty()) continue;  // a system with no core of its own: it only names a folder
        CoreRow row;
        row.emulator_index = std::atoi(f[2].c_str());
        row.emulator = f[3];
        row.libretro = f[4] == "libretro";
        row.core = f[5];
        row.is_default = f[6] == "1";
        systems[s].second.cores.push_back(std::move(row));
    }
    return rows;
}

bool EmuelecTable::load_tsv(const std::string& path, std::string& error) {
    std::ifstream probe(path, std::ios::binary);
    if (!probe) {
        error = "cannot open " + path;
        return false;
    }
    if (load_text(read_file(path)) == 0) {
        error = "no rows in " + path;
        return false;
    }
    return true;
}

const std::vector<std::pair<std::string, EmuelecTable::System>>* EmuelecTable::release(const std::string& tag) const {
    for (const auto& item : releases_) {
        if (item.first == tag) return &item.second;
    }
    return nullptr;
}

// ---- EmuELEC fingerprint ---------------------------------------------------------------------

namespace {

// Builds the declaration of one system under one release.
Declaration system_declaration(const std::string& name, const EmuelecTable::System& system, const std::string& tag,
                               const std::string& confidence) {
    Declaration entry;
    entry.system = name;
    entry.source = "upstream@" + tag;
    entry.confidence = confidence;
    entry.version_tag = tag;

    std::string libretro_default;
    bool standalone_default = false;
    int first_emulator = -1;
    bool first_is_standalone = false;
    for (const EmuelecTable::CoreRow& row : system.cores) {
        if (first_emulator < 0 || row.emulator_index < first_emulator) {
            first_emulator = row.emulator_index;
            first_is_standalone = !row.libretro;
        }
        if (row.is_default) {
            if (row.libretro) libretro_default = row.core;
            else standalone_default = true;
        }
    }
    // The nominal default comes first in the candidate list.
    if (!libretro_default.empty()) entry.candidates.push_back(libretro_default);
    for (const EmuelecTable::CoreRow& row : system.cores) {
        if (!row.libretro || row.core == libretro_default) continue;
        entry.candidates.push_back(row.core);
    }

    const bool has_libretro = !entry.candidates.empty();
    if (has_libretro && entry.candidates.size() == 1 && !standalone_default) {
        // One libretro core and nothing competing with it: a plain answer.
        entry.core = entry.candidates.front();
    } else if (!libretro_default.empty()) {
        entry.core = libretro_default;
        entry.ambiguous = first_is_standalone;  // the front end would start the standalone one
    } else {
        entry.ambiguous = has_libretro && standalone_default;
    }
    return entry;
}

// Per-game <core> overrides in a gamelist.xml: a direct statement by the user.
bool read_gamelist_overrides(const fs::path& gamelist, const std::string& system, const std::string& root,
                             std::vector<Declaration>& out) {
    std::ifstream probe(gamelist, std::ios::binary);
    if (!probe) return false;
    probe.close();
    const std::string text = read_file(gamelist);
    std::size_t pos = 0;
    for (;;) {
        std::size_t next = 0;
        const std::string block = between(text, "game", pos, next);
        if (next == 0) break;
        pos = next;
        std::size_t unused = 0;
        const std::string core = trim(xml_text(between(block, "core", 0, unused)));
        const std::string path = trim(xml_text(between(block, "path", 0, unused)));
        if (core.empty() || path.empty()) continue;

        std::string relative = path;
        if (relative.rfind("./", 0) == 0) relative.erase(0, 2);
        const fs::path full = fs::path(relative).is_absolute() ? fs::path(relative) : gamelist.parent_path() / relative;
        Declaration entry;
        entry.system = system;
        entry.game = game_path(full, root);
        entry.core = core;
        entry.source = "gamelist";
        entry.confidence = "high";
        out.push_back(std::move(entry));
    }
    return true;
}

}  // namespace

EmuelecResult rank_emuelec(const std::vector<std::string>& folder_names, const EmuelecTable& table) {
    EmuelecResult result;

    std::set<std::string> known;  // every system name any release has
    for (const std::string& tag : table.tags()) {
        if (const auto* systems = table.release(tag)) {
            for (const auto& item : *systems) known.insert(item.first);
        }
    }
    std::set<std::string> drive;
    for (const std::string& name : folder_names) {
        const std::string key = lower(name);
        if (known.count(key)) drive.insert(key);
        else result.ignored.push_back(name);
    }
    if (drive.empty()) return result;

    for (const std::string& tag : table.tags()) {
        const auto* systems = table.release(tag);
        if (!systems) continue;
        std::set<std::string> have;
        for (const auto& item : *systems) have.insert(item.first);
        VersionScore score;
        score.tag = tag;
        for (const std::string& name : drive) {
            if (!have.count(name)) ++score.missing;
        }
        for (const std::string& name : have) {
            if (!drive.count(name)) ++score.extra;
        }
        result.ranking.push_back(score);
    }
    // Older releases first on a full tie would favour them for no reason, so the sort is stable
    // and ties are reported rather than broken.
    std::stable_sort(result.ranking.begin(), result.ranking.end(), [](const VersionScore& a, const VersionScore& b) {
        if (a.missing != b.missing) return a.missing < b.missing;
        return a.extra < b.extra;
    });
    if (result.ranking.empty()) return result;

    const VersionScore& best = result.ranking.front();
    result.version_tag = best.tag;
    for (const VersionScore& score : result.ranking) {
        if (score.missing == best.missing && score.extra == best.extra) result.tied_tags.push_back(score.tag);
    }
    result.confidence = result.tied_tags.size() == 1 ? "medium" : "low";

    const auto* systems = table.release(best.tag);
    for (const auto& item : *systems) {
        if (!drive.count(item.first)) continue;
        Declaration entry = system_declaration(item.first, item.second, best.tag, result.confidence);
        if (result.tied_tags.size() > 1) {
            // Several releases fit: only what every tied release agrees on is a usable answer.
            std::vector<std::string> common = entry.candidates;
            bool same_default = true;
            for (const std::string& tag : result.tied_tags) {
                const auto* other = table.release(tag);
                const EmuelecTable::System* match = nullptr;
                for (const auto& sys : *other) {
                    if (sys.first == item.first) match = &sys.second;
                }
                if (!match) {
                    common.clear();
                    same_default = false;
                    continue;
                }
                const Declaration theirs = system_declaration(item.first, *match, tag, result.confidence);
                std::vector<std::string> kept;
                for (const std::string& core : common) {
                    if (std::find(theirs.candidates.begin(), theirs.candidates.end(), core) != theirs.candidates.end()) {
                        kept.push_back(core);
                    }
                }
                common = kept;
                if (theirs.core != entry.core) same_default = false;
            }
            entry.candidates = common;
            if (!same_default) entry.core.clear();
            entry.source = "folder-only";
        }
        result.declarations.push_back(std::move(entry));
    }
    return result;
}

bool declare_emuelec(const std::string& root, const EmuelecTable& table, EmuelecResult& out, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        error = "not a folder: " + root;
        return false;
    }
    if (table.empty()) {
        error = "the EmuELEC system table is empty";
        return false;
    }
    std::vector<std::string> names;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_directory(type_ec)) names.push_back(it->path().filename().string());
    }
    out = rank_emuelec(names, table);

    // Gamelist overrides win over the release guess for the games they name.
    for (const std::string& name : names) {
        const fs::path gamelist = fs::path(root) / name / "gamelist.xml";
        if (fs::exists(gamelist, ec) && !read_gamelist_overrides(gamelist, lower(name), root, out.declarations)) {
            out.problems.push_back("cannot read " + gamelist.generic_string());
        }
    }
    return true;
}

}  // namespace poniaident
