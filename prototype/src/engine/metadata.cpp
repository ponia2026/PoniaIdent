// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/metadata.h"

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

}  // namespace poniaident
