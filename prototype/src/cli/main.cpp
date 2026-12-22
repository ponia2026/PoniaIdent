// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "poniaident/identify.h"

namespace {

constexpr const char* kVersion = "0.1.0";

void print_usage() {
    std::printf(
        "poniaident %s - ROM set identification\n"
        "\n"
        "usage:\n"
        "  poniaident scan <folder> --dat <file> [--json] [--all]\n"
        "  poniaident identify <archive.zip> --dat <file> [--json]\n"
        "\n"
        "options:\n"
        "  --dat <file>  MAME or FBNeo style xml dat to match against (required,\n"
        "                may be repeated: earlier dats win ties)\n"
        "  --json        machine readable output for other programs\n"
        "  --all         list every archive, including ones with no match\n",
        kVersion);
}

std::string json_escape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) out += '?';
                else out += c;
        }
    }
    return out;
}

std::string json_array(const std::vector<std::string>& values) {
    std::string out = "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) out += ',';
        out += '"';
        out += json_escape(values[i]);
        out += '"';
    }
    out += ']';
    return out;
}

std::string json_needs(const std::vector<poniaident::Candidate::MissingGroup>& groups) {
    std::string out = "[";
    for (std::size_t i = 0; i < groups.size(); ++i) {
        if (i) out += ',';
        out += "{\"set\":\"";
        out += json_escape(groups[i].set);
        out += "\",\"missing\":";
        out += std::to_string(groups[i].count);
        out += groups[i].bios ? ",\"bios\":true}" : ",\"bios\":false}";
    }
    out += ']';
    return out;
}

void print_candidate_json(const poniaident::Candidate& candidate) {
    std::printf(
        "{\"set\":\"%s\",\"system\":\"%s\",\"core\":\"%s\",\"core_reason\":\"%s\","
        "\"confidence\":\"%s\",\"score\":%.4f,\"completeness\":%.4f,\"purity\":%.4f,"
        "\"name_match\":%s,\"bios\":%s,\"matched\":%zu,\"identifying\":%zu,"
        "\"expected\":%zu,\"inherited\":%zu,\"inherited_from\":%s,"
        "\"missing\":%s,\"needs\":%s}",
        json_escape(candidate.set).c_str(), json_escape(candidate.system).c_str(),
        json_escape(candidate.core).c_str(), json_escape(candidate.core_reason).c_str(),
        poniaident::to_string(candidate.confidence), candidate.score, candidate.completeness,
        candidate.purity, candidate.name_match ? "true" : "false",
        candidate.bios ? "true" : "false", candidate.matched, candidate.identifying,
        candidate.expected, candidate.inherited,
        json_array(candidate.inherited_from).c_str(),
        json_array(candidate.missing).c_str(), json_needs(candidate.needs).c_str());
}

void print_json(const std::vector<poniaident::Identification>& results,
                const std::vector<std::string>& dats) {
    std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"dats\":%s,\"archives\":[", kVersion,
                json_array(dats).c_str());
    for (std::size_t i = 0; i < results.size(); ++i) {
        const poniaident::Identification& result = results[i];
        if (i) std::printf(",");
        std::printf("{\"path\":\"%s\",\"dat_core\":\"%s\",\"entries\":%zu,\"candidates\":[",
                    json_escape(result.path).c_str(), json_escape(result.dat_core).c_str(),
                    result.entry_count);
        for (std::size_t c = 0; c < result.candidates.size(); ++c) {
            if (c) std::printf(",");
            print_candidate_json(result.candidates[c]);
        }
        std::printf("]}");
    }
    std::printf("]}\n");
}

std::string short_name(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

void print_human(const std::vector<poniaident::Identification>& results, bool show_all) {
    std::printf("%-32s %-6s %-9s %-14s %-10s %s\n", "ARCHIVE", "SCORE", "CONFIDENCE", "SYSTEM",
                "CORE", "SET (missing)");
    std::printf("%-32s %-6s %-9s %-14s %-10s %s\n", "--------------------------------", "------",
                "---------", "--------", "----------", "----------------------------------------");

    std::size_t certain = 0, probable = 0, weak = 0, unknown = 0;
    for (const poniaident::Identification& result : results) {
        std::string name = short_name(result.path);
        if (name.size() > 32) name = name.substr(0, 29) + "...";

        if (result.candidates.empty()) {
            ++unknown;
            if (show_all) {
                std::printf("%-32s %-6s %-9s %-14s %-10s %s\n", name.c_str(), "-", "unknown", "-", "-", "-");
            }
            continue;
        }

        const poniaident::Candidate& best = result.candidates.front();
        switch (best.confidence) {
            case poniaident::Confidence::certain: ++certain; break;
            case poniaident::Confidence::probable: ++probable; break;
            case poniaident::Confidence::weak: ++weak; break;
            default: ++unknown; break;
        }

        std::string detail = best.set;
        if (best.bios) detail += "  (bios)";
        if (best.inherited > 0) detail += "  (+" + std::to_string(best.inherited) + " from parent/bios)";
        if (!best.missing.empty()) {
            detail += "  (-" + std::to_string(best.missing.size()) + "/" +
                      std::to_string(best.expected) + ")";
            // Say which zip is missing, not just how many files: "needs 1944.zip: 21" is
            // something the user can act on, "-21/24" is not.
            for (const poniaident::Candidate::MissingGroup& group : best.needs) {
                if (group.set == best.set) continue;
                detail += "  needs " + group.set + ".zip:" + std::to_string(group.count);
                if (group.bios) detail += " (bios)";
            }
        }

        char score[16];
        std::snprintf(score, sizeof score, "%.2f", best.score);
        std::printf("%-32s %-6s %-9s %-14s %-10s %s\n", name.c_str(), score,
                    poniaident::to_string(best.confidence),
                    best.system.empty() ? "-" : best.system.c_str(),
                    best.core.empty() ? "-" : best.core.c_str(), detail.c_str());
    }

    std::printf("\n%zu archives: %zu certain, %zu probable, %zu weak, %zu unknown\n",
                results.size(), certain, probable, weak, unknown);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 2;
    }

    const std::string command = argv[1];
    if (command == "-h" || command == "--help" || command == "help") {
        print_usage();
        return 0;
    }
    if (command == "--version") {
        std::printf("poniaident %s\n", kVersion);
        return 0;
    }
    if (command != "scan" && command != "identify") {
        std::fprintf(stderr, "unknown command: %s\n\n", command.c_str());
        print_usage();
        return 2;
    }

    std::string target;
    std::vector<std::string> dat_paths;
    bool json = false;
    bool show_all = false;

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--dat") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--dat needs a file\n");
                return 2;
            }
            dat_paths.push_back(argv[++i]);
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--all") {
            show_all = true;
        } else if (arg.rfind("--", 0) == 0) {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            return 2;
        } else if (target.empty()) {
            target = arg;
        } else {
            std::fprintf(stderr, "unexpected argument: %s\n", arg.c_str());
            return 2;
        }
    }

    if (target.empty() || dat_paths.empty()) {
        std::fprintf(stderr, "both a target and --dat are required\n\n");
        print_usage();
        return 2;
    }

    poniaident::Identifier identifier;
    std::string err;
    for (const std::string& dat_path : dat_paths) {
        if (!identifier.load_dat(dat_path, err)) {
            std::fprintf(stderr, "cannot load dat %s: %s\n", dat_path.c_str(), err.c_str());
            return 1;
        }
    }

    std::vector<poniaident::Identification> results;
    std::vector<std::string> errors;

    if (command == "identify") {
        poniaident::Identification identification;
        if (!identifier.identify(target, identification, err)) {
            std::fprintf(stderr, "cannot read archive: %s\n", err.c_str());
            return 1;
        }
        results.push_back(std::move(identification));
    } else {
        if (!identifier.scan_folder(target, results, errors)) {
            for (const std::string& message : errors) std::fprintf(stderr, "%s\n", message.c_str());
            return 1;
        }
        for (const std::string& message : errors) std::fprintf(stderr, "skipped %s\n", message.c_str());
    }

    if (json) {
        print_json(results, identifier.dats());
    } else {
        std::string cores;
        for (const std::string& core : identifier.dats()) {
            if (!cores.empty()) cores += ", ";
            cores += core;
        }
        std::fprintf(stderr, "dat: %zu sets, cores %s\n", identifier.set_count(), cores.c_str());
        print_human(results, show_all);
    }
    return 0;
}
