// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/metadata.h"

#include <cctype>
#include <sstream>

namespace poniaident {
namespace {

std::string trim(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream stream(text);
    std::string word;
    while (stream >> word) out.push_back(word);
    return out;
}

// The last value of a key (a later line wins, as in the Pegasus format).
std::string value_of(const MetadataFields& fields, const char* key) {
    std::string out;
    for (const auto& field : fields) {
        if (field.first == key) out = field.second;
    }
    return out;
}

bool is_core_name(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    for (const char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

}  // namespace

bool find_generator(const std::string& text, GeneratorMark& out) {
    static const std::string kPrefix = "# generator:";
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string bare = trim(line);
        if (bare.empty()) continue;
        if (bare[0] != '#') return false;  // the comment lines at the top are over
        if (bare.compare(0, kPrefix.size(), kPrefix) != 0) continue;
        const std::vector<std::string> parts = words(bare.substr(kPrefix.size()));
        if (parts.size() < 2) return false;
        out = GeneratorMark();
        out.app = parts[0];
        out.version = parts[1];
        for (std::size_t i = 2; i < parts.size(); ++i) out.mode += (out.mode.empty() ? "" : " ") + parts[i];
        return true;
    }
    return false;
}

std::string generator_line(const GeneratorMark& mark) {
    std::string line = "# generator: " + mark.app + " " + mark.version;
    if (!mark.mode.empty()) line += " " + mark.mode;
    return line;
}

MetadataCores metadata_cores(const MetadataFields& collection, const MetadataFields& game, bool has_generator) {
    MetadataCores out;
    const std::string chosen = trim(value_of(game, "x-core"));
    std::string fallback = trim(value_of(game, "x-core-default"));
    if (fallback.empty()) fallback = trim(value_of(collection, "x-core-default"));

    if (!chosen.empty() && has_generator) {
        out.declared = true;
        out.declaration.core = words(chosen).front();
        out.declaration.source = "metadata-game";
        out.declaration.confidence = "high";
    } else if (!chosen.empty() || !fallback.empty()) {
        // Without a generator line, x-core is of unknown meaning: read as a default.
        const std::vector<std::string> parts = words(chosen.empty() ? fallback : chosen);
        out.declared = true;
        out.declaration.core = parts.front();
        out.declaration.source = "metadata-default";
        out.declaration.confidence = "medium";
        if (parts.size() > 1 && chosen.empty()) out.declaration.version_tag = parts[1];  // the default's source
    }

    std::istringstream lines(value_of(game, "x-core-tested"));
    std::string line;
    while (std::getline(lines, line)) {
        const std::string bare = trim(line);
        if (bare.empty()) continue;
        const std::vector<std::string> parts = words(bare);
        if (parts.size() < 3 || !is_core_name(parts[0]) || (parts[2] != "ok" && parts[2] != "fails")) {
            out.problems.push_back(bare);
            continue;
        }
        TestedCore run;
        run.core = parts[0];
        run.target = parts[1] == "-" ? std::string() : parts[1];
        run.ok = parts[2] == "ok";
        out.tested.push_back(run);
    }
    return out;
}

std::string tested_line(const TestedCore& run, const std::string& date) {
    std::string line = run.core + " " + (run.target.empty() ? std::string("-") : run.target) + (run.ok ? " ok" : " fails");
    if (!date.empty()) line += " " + date;
    return line;
}

std::string merge_tested(const std::string& current, const std::vector<TestedCore>& runs, const std::string& date) {
    auto replaced = [&runs](const std::vector<std::string>& parts) {
        if (parts.size() < 3) return false;
        const std::string target = parts[1] == "-" ? std::string() : parts[1];
        for (const TestedCore& run : runs) {
            if (run.core == parts[0] && run.target == target) return true;
        }
        return false;
    };
    std::string out;
    std::istringstream lines(current);
    std::string line;
    while (std::getline(lines, line)) {
        const std::string bare = trim(line);
        if (bare.empty() || replaced(words(bare))) continue;
        out += (out.empty() ? "" : "\n") + bare;
    }
    for (const TestedCore& run : runs) out += (out.empty() ? "" : "\n") + tested_line(run, date);
    return out;
}

void read_metadata(const std::string& text, MetadataFile& out) {
    out = MetadataFile();
    out.has_generator = find_generator(text, out.generator);
    // Indices, not pointers: both vectors grow while the file is read.
    enum { kNoBlock, kCollection, kGame } current = kNoBlock;
    std::string key;

    auto add = [&](const std::string& value, bool continuation) {
        if (current == kNoBlock) return;
        MetadataGame* game = current == kGame ? &out.games.back() : nullptr;
        MetadataFields* block = game ? &game->fields : &out.collections.back();
        if (game && (key == "file" || key == "files")) {
            std::string file = value;
            if (file.size() > 2 && file[0] == '-' && (file[1] == ' ' || file[1] == '\t')) file = trim(file.substr(1));
            if (!file.empty()) game->files.push_back(file);
        }
        if (continuation && !block->empty() && block->back().first == key) {
            std::string& joined = block->back().second;
            joined += (joined.empty() ? "" : "\n") + value;
        } else {
            block->emplace_back(key, value);
        }
    };

    std::istringstream stream(text);
    std::string line;
    bool first = true;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        first = false;
        const std::string bare = trim(line);
        if (bare.empty() || bare[0] == '#') continue;
        if (line[0] == ' ' || line[0] == '\t') {
            if (!key.empty()) add(bare, true);
            continue;
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        key = trim(line.substr(0, colon));
        for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const std::string value = trim(line.substr(colon + 1));
        if (key == "collection") {
            out.collections.emplace_back();
            current = kCollection;
        } else if (key == "game") {
            if (out.collections.empty()) out.collections.emplace_back();
            out.games.emplace_back();
            out.games.back().collection = out.collections.size() - 1;
            current = kGame;
        }
        add(value, false);
    }
}

bool may_rewrite(const MetadataFile& file, const std::string& app) {
    return file.has_generator && !app.empty() && file.generator.app == app;
}

std::vector<MetadataCores> metadata_cores(const MetadataFile& file) {
    std::vector<MetadataCores> out;
    static const MetadataFields kNone;
    for (const MetadataGame& game : file.games) {
        const MetadataFields& collection =
            game.collection < file.collections.size() ? file.collections[game.collection] : kNone;
        out.push_back(metadata_cores(collection, game.fields, file.has_generator));
    }
    return out;
}

}  // namespace poniaident
