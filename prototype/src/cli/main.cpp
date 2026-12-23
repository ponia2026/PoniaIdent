// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <algorithm>
#include <filesystem>
#include <map>

#include "poniaident/identify.h"
#include "poniaident/layout.h"
#include "poniaident/pack.h"

namespace {

constexpr const char* kVersion = "1.0.0-rc1";

void print_usage() {
    std::printf(
        "poniaident %s - ROM set identification\n"
        "\n"
        "usage:\n"
        "  poniaident scan <folder> [--pack <file> | --dat <file>] [--json] [--all]\n"
        "  poniaident identify <archive.zip> [--pack <file> | --dat <file>] [--json]\n"
        "  poniaident pack <out.pidb> --dat <file> [--dat <file> ...]\n"
        "  poniaident plan <pegasus-root> [--pack <file> | --dat <file>] [--json]    read the core each Pegasus game declares\n"
        "  poniaident survey <root> [--json]    what kind of collection a folder is\n"
        "\n"
        "options:\n"
        "  --pack <file> answer pack to match against; without --pack and --dat the\n"
        "                poniaident.pidb next to the program is used\n"
        "  --dat <file>  MAME or FBNeo style xml dat to match against (may be repeated:\n"
        "                earlier sources win ties). `pack` turns dats into a pack.\n"
        "  --json        machine readable output for other programs\n"
        "  --ndjson      one JSON object per line, written folder by folder as the scan\n"
        "                goes (header, archive, folder, skipped, summary lines)\n"
        "  --recursive   scan the folder and every folder below it (-r)\n"
        "  --all         list every archive, including ones with no match\n"
        "  --system <s>  which dat family this folder is (mame, fbneo), so two dats\n"
        "                that describe the same romset do not fight over it\n",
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

std::string json_message(const poniaident::Message& message) {
    return "{\"code\":\"" + json_escape(message.code) + "\",\"args\":" + json_array(message.args) + "}";
}

std::string json_messages(const std::vector<poniaident::Message>& messages) {
    std::string out = "[";
    for (std::size_t i = 0; i < messages.size(); ++i) {
        if (i) out += ',';
        out += json_message(messages[i]);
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
        "\"missing\":%s,\"needs\":%s,\"split_package\":%s,\"needs_parent\":\"%s\","
        "\"relation_only\":%s,\"dat\":\"%s\",\"alias\":%s,\"alias_exact\":%s,"
        "\"wrong_system\":%s,\"revised\":%s,\"changed\":%zu,"
        "\"driver_status\":\"%s\",\"baddump\":%zu,\"nodump\":%zu,\"merged\":%s,\"extras\":%zu,"
        "\"title\":\"%s\",\"reason\":%s}",
        json_escape(candidate.set).c_str(), json_escape(candidate.system).c_str(),
        json_escape(candidate.core).c_str(), json_escape(candidate.core_reason).c_str(),
        poniaident::to_string(candidate.confidence), candidate.score, candidate.completeness,
        candidate.purity, candidate.name_match ? "true" : "false",
        candidate.bios ? "true" : "false", candidate.matched, candidate.identifying,
        candidate.expected, candidate.inherited,
        json_array(candidate.inherited_from).c_str(),
        json_array(candidate.missing).c_str(), json_needs(candidate.needs).c_str(),
        candidate.split_package ? "true" : "false",
        json_escape(candidate.needs_parent).c_str(),
        candidate.relation_only ? "true" : "false", json_escape(candidate.dat).c_str(),
        candidate.alias ? "true" : "false", candidate.alias_exact ? "true" : "false",
        candidate.wrong_system ? "true" : "false", candidate.revised ? "true" : "false",
        candidate.changed, json_escape(candidate.driver_status).c_str(), candidate.baddump,
        candidate.nodump, candidate.merged ? "true" : "false", candidate.extras,
        json_escape(candidate.title).c_str(), json_message(candidate.reason).c_str());
}

std::string json_core_choice(const poniaident::CoreChoice& choice) {
    std::string out = "{\"core\":\"";
    out += json_escape(choice.core);
    out += "\",\"reason\":\"";
    out += json_escape(choice.reason);
    out += "\",\"reason_msg\":";
    out += json_message(choice.reason_msg);
    out += ",\"notes\":";
    out += json_messages(choice.notes);
    out += ",\"note\":\"";
    out += json_escape(choice.note);
    out += "\",\"verified\":";
    out += choice.verified ? "true" : "false";
    out += ",\"inferred\":";
    out += choice.inferred ? "true" : "false";
    out += ",\"options\":[";
    for (std::size_t i = 0; i < choice.options.size(); ++i) {
        const poniaident::CoreOption& option = choice.options[i];
        if (i) out += ',';
        out += "{\"core\":\"";
        out += json_escape(option.core);
        out += "\",\"score\":";
        out += std::to_string(option.score);
        out += ",\"completeness\":";
        out += std::to_string(option.completeness);
        out += ",\"verified\":";
        out += option.verified ? "true" : "false";
        out += ",\"driver_status\":\"";
        out += json_escape(option.driver_status);
        out += "\",\"guess\":";
        out += option.guess ? "true" : "false";
        out += ",\"available\":";
        out += option.available ? "true" : "false";
        out += ",\"first_download\":";
        out += option.first_download ? "true" : "false";
        out += '}';
    }
    out += "]}";
    return out;
}

// One archive as a JSON object; `type` is the NDJSON line type, empty for the plain document.
void print_archive_json(const poniaident::Identification& result, const char* type) {
    std::printf("{");
    if (type && *type) std::printf("\"type\":\"%s\",", type);
    std::printf("\"path\":\"%s\",\"dat_core\":\"%s\",\"entries\":%zu,\"core_choice\":%s,"
                "\"candidates\":[",
                json_escape(result.path).c_str(), json_escape(result.dat_core).c_str(),
                result.entry_count, json_core_choice(result.core_choice).c_str());
    for (std::size_t c = 0; c < result.candidates.size(); ++c) {
        if (c) std::printf(",");
        print_candidate_json(result.candidates[c]);
    }
    std::printf("]}");
}

void print_json(const std::vector<poniaident::Identification>& results,
                const std::vector<std::string>& dats) {
    std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"dats\":%s,\"archives\":[", kVersion,
                json_array(dats).c_str());
    for (std::size_t i = 0; i < results.size(); ++i) {
        if (i) std::printf(",");
        print_archive_json(results[i], nullptr);
    }
    std::printf("]}\n");
}

// Line oriented output for a front end that wants to show progress: one JSON object per line,
// flushed as soon as it is known. Lines are typed: header, archive, folder, skipped, summary.
void print_ndjson_header(const std::vector<std::string>& dats) {
    std::printf("{\"type\":\"header\",\"tool\":\"poniaident\",\"version\":\"%s\",\"dats\":%s}\n",
                kVersion, json_array(dats).c_str());
    std::fflush(stdout);
}

void print_ndjson_folder(const std::string& folder,
                         const std::vector<poniaident::Identification>& results) {
    for (const poniaident::Identification& result : results) {
        print_archive_json(result, "archive");
        std::printf("\n");
    }
    std::printf("{\"type\":\"folder\",\"path\":\"%s\",\"archives\":%zu}\n",
                json_escape(folder).c_str(), results.size());
    std::fflush(stdout);
}

bool file_exists(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return false;
    std::fclose(file);
    return true;
}

// The answer pack that is installed together with the program: next to the executable, or in
// the current folder. Empty when there is none.
std::string find_default_pack(const char* argv0) {
    const std::string program = argv0 ? argv0 : "";
    const std::size_t slash = program.find_last_of("/\\");
    const std::string folder = slash == std::string::npos ? std::string() : program.substr(0, slash + 1);
    for (const std::string& candidate : {folder + "poniaident.pidb", std::string("poniaident.pidb")}) {
        if (file_exists(candidate)) return candidate;
    }
    return std::string();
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
                const std::string core_text = result.core_choice.core.empty()
                                                  ? "-"
                                                  : result.core_choice.core + "?";
                std::printf("%-32s %-6s %-9s %-14s %-10s %s\n", name.c_str(), "-", "unknown", "-",
                            core_text.c_str(), "(no dat knows it)");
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

        // The core column answers "which .so do I run", which is not always the dat that
        // produced the best candidate: that is what core_choice decides.
        std::string core_text = result.core_choice.core.empty() ? best.core : result.core_choice.core;
        if (result.core_choice.inferred) core_text += "?";

        std::string detail = best.set;
        // If another core's dat also takes this romset, say so: that is a fallback worth having.
        // On a verified row the answer is already "it runs", so the alternate is only noise there
        // (the JSON still carries every option).
        if (result.core_choice.options.size() > 1 && !result.core_choice.verified) {
            detail += "  [alt:";
            for (std::size_t o = 1; o < result.core_choice.options.size(); ++o) {
                detail += " " + result.core_choice.options[o].core;
            }
            detail += "]";
        }
        if (best.bios) detail += "  (bios)";
        if (best.split_package) {
            detail += "  (diff pack " + std::to_string(best.matched) + "/" +
                      std::to_string(best.expected) + ")";
        }
        if (!best.needs_parent.empty()) {
            // The parent zip is what turns a diff package into a runnable romset.
            for (const poniaident::Candidate::MissingGroup& group : best.needs) {
                if (group.set != best.needs_parent) continue;
                detail += "  needs " + group.set + ".zip:" + std::to_string(group.count);
            }
        }
        if (best.merged) detail += "  (merged pack, +" + std::to_string(best.extras) + " extra files)";
        if (best.revised) {
            detail += "  (revision of " + best.set + ": " + std::to_string(best.changed) +
                      " files differ)";
        }
        if (best.relation_only) detail += "  (name relation only, nothing verified)";
        if (best.alias && best.alias_exact) detail += "  (renamed copy, content identical)";
        if (best.alias && !best.alias_exact) {
            const std::string base = short_name(result.path);
            const std::size_t dot = base.find_last_of('.');
            detail += "  (no dat has " + (dot == std::string::npos ? base : base.substr(0, dot)) +
                      "; closest is this)";
        }
        if (best.wrong_system) detail += "  (belongs to the other system)";
        if (best.inherited > 0) detail += "  (+" + std::to_string(best.inherited) + " from parent/bios)";
        if (!best.missing.empty()) {
            detail += "  (-" + std::to_string(best.missing.size()) + "/" +
                      std::to_string(best.expected) + ")";
            // Say which zip is missing, not just how many files: "needs 1944.zip: 21" is
            // something the user can act on, "-21/24" is not.
            for (const poniaident::Candidate::MissingGroup& group : best.needs) {
                if (group.set == best.set) continue;
                detail += "  needs " + group.set + ".zip";
                if (group.count > 0) detail += ":" + std::to_string(group.count);
                if (group.bios) detail += " (bios)";
            }
        }

        char score[16];
        std::snprintf(score, sizeof score, "%.2f", best.score);
        std::printf("%-32s %-6s %-9s %-14s %-10s %s\n", name.c_str(), score,
                    poniaident::to_string(best.confidence),
                    best.system.empty() ? "-" : best.system.c_str(),
                    core_text.empty() ? "-" : core_text.c_str(), detail.c_str());
    }

    std::printf("\n%zu archives: %zu certain, %zu probable, %zu weak, %zu unknown\n",
                results.size(), certain, probable, weak, unknown);
}

// What a root folder is: Pegasus or EmuELEC style or a bare pile of roms, how each first-level
// folder is read, and for Pegasus how many games declare which core.
int run_survey(const std::string& root, bool json) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        std::fprintf(stderr, "not a folder: %s\n", root.c_str());
        return 1;
    }
    const poniaident::Layout layout = poniaident::detect_layout(root);

    struct Row {
        std::string name;
        poniaident::FolderClass klass;
    };
    std::vector<Row> rows;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (!it->is_directory(type_ec)) continue;
        std::string name = it->path().filename().string();
        if (name.empty()) continue;
        rows.push_back({name, poniaident::classify_folder(name)});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.name < b.name; });

    // Pegasus: count games per declared core family, and per core.
    std::map<std::string, std::size_t> by_core;
    std::size_t games = 0, declared = 0, metadata_files = 0;
    if (layout == poniaident::Layout::pegasus) {
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code type_ec;
            if (!it->is_regular_file(type_ec)) continue;
            if (it->path().filename().string() != "metadata.pegasus.txt") continue;
            std::vector<poniaident::PegasusCollection> collections;
            std::string read_err;
            if (!poniaident::read_pegasus_metadata(it->path().string(), collections, read_err)) continue;
            ++metadata_files;
            for (const poniaident::PegasusCollection& c : collections) {
                for (const poniaident::PegasusGame& g : c.games) {
                    ++games;
                    if (g.declared.family.empty()) continue;
                    ++declared;
                    ++by_core[g.declared.core];
                }
            }
        }
    }

    const char* kind_names[] = {"infrastructure", "arcade_dat", "arcade_open", "other_system", "unknown"};
    if (json) {
        std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"layout\":\"%s\",\"folders\":[",
                    kVersion, poniaident::to_string(layout));
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (i) std::printf(",");
            std::printf("{\"name\":\"%s\",\"kind\":\"%s\",\"system\":\"%s\",\"dat_family\":\"%s\"}",
                        json_escape(rows[i].name).c_str(), kind_names[static_cast<int>(rows[i].klass.kind)],
                        json_escape(rows[i].klass.system).c_str(),
                        json_escape(rows[i].klass.dat_family).c_str());
        }
        std::printf("],\"pegasus\":{\"metadata_files\":%zu,\"games\":%zu,\"declared\":%zu,\"cores\":{",
                    metadata_files, games, declared);
        bool first = true;
        for (const auto& item : by_core) {
            std::printf("%s\"%s\":%zu", first ? "" : ",", json_escape(item.first).c_str(), item.second);
            first = false;
        }
        std::printf("}}}\n");
        return 0;
    }

    std::printf("layout: %s\n\n", poniaident::to_string(layout));
    std::printf("%-24s %-15s %-14s %s\n", "FOLDER", "KIND", "SYSTEM", "DAT");
    for (const Row& row : rows) {
        std::printf("%-24s %-15s %-14s %s\n", row.name.c_str(),
                    kind_names[static_cast<int>(row.klass.kind)],
                    row.klass.system.empty() ? "-" : row.klass.system.c_str(),
                    row.klass.dat_family.empty() ? "-" : row.klass.dat_family.c_str());
    }
    if (layout == poniaident::Layout::pegasus) {
        std::printf("\n%zu metadata files, %zu games, %zu declare a core\n", metadata_files, games, declared);
        for (const auto& item : by_core) std::printf("  %-18s %zu\n", item.first.c_str(), item.second);
    }
    return 0;
}

// One Pegasus game, answered from what the collection itself declares. A game that declares the
// FBNeo family is taken at its word and no dat is read for it (the MAME lists would only call an
// FBNeo romset incomplete). A MAME-family game is identified against the answer pack. Any other
// declared core is reported as declared, nothing is checked.
int run_plan(const std::string& root, poniaident::Identifier& identifier, bool json) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        std::fprintf(stderr, "not a folder: %s\n", root.c_str());
        return 1;
    }
    if (poniaident::detect_layout(root) != poniaident::Layout::pegasus) {
        std::fprintf(stderr, "no metadata.pegasus.txt found: plan reads Pegasus collections, use scan for the rest\n");
        return 1;
    }

    std::size_t declared_only = 0, from_dat = 0, missing = 0, unsupported = 0;
    bool first = true;
    if (json) std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"games\":[", kVersion);
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (!it->is_regular_file(type_ec) || it->path().filename().string() != "metadata.pegasus.txt") continue;
        std::vector<poniaident::PegasusCollection> collections;
        std::string read_err;
        if (!poniaident::read_pegasus_metadata(it->path().string(), collections, read_err)) continue;
        const fs::path base = it->path().parent_path();

        for (const poniaident::PegasusCollection& collection : collections) {
            for (const poniaident::PegasusGame& game : collection.games) {
                for (const std::string& file : game.files) {
                    const fs::path full = fs::path(file).is_absolute() ? fs::path(file) : base / file;
                    std::string how = "declared";  // declared | dat | missing | unsupported
                    std::string core = game.declared.core;
                    poniaident::Identification identification;
                    bool identified = false;

                    if (!fs::exists(full, type_ec)) {
                        how = "missing";
                        ++missing;
                    } else if (game.declared.family == "mame" || game.declared.family.empty()) {
                        std::string ext = full.extension().string();
                        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        std::string err;
                        if (ext != ".zip") {
                            how = "unsupported";
                            ++unsupported;
                        } else if (identifier.identify(full.string(), identification, err)) {
                            how = "dat";
                            identified = true;
                            ++from_dat;
                            if (!identification.core_choice.core.empty()) core = identification.core_choice.core;
                        } else {
                            how = "unsupported";
                            ++unsupported;
                        }
                    } else {
                        ++declared_only;
                    }

                    const std::string rel = fs::relative(full, root, type_ec).generic_string();
                    if (json) {
                        std::printf("%s{\"collection\":\"%s\",\"game\":\"%s\",\"path\":\"%s\","
                                    "\"declared\":\"%s\",\"how\":\"%s\",\"core\":\"%s\"",
                                    first ? "" : ",", json_escape(collection.name).c_str(),
                                    json_escape(game.title).c_str(), json_escape(rel).c_str(),
                                    json_escape(game.declared.core).c_str(), how.c_str(), json_escape(core).c_str());
                        if (identified) {
                            std::printf(",\"identification\":");
                            print_archive_json(identification, nullptr);
                        }
                        std::printf("}");
                    } else {
                        std::string detail;
                        if (identified && !identification.candidates.empty()) {
                            const poniaident::Candidate& best = identification.candidates.front();
                            detail = best.set + " " + poniaident::to_string(best.confidence);
                        }
                        std::printf("%-12s %-14s %-24s %s %s\n", how.c_str(), core.empty() ? "-" : core.c_str(),
                                    collection.name.c_str(), rel.c_str(), detail.c_str());
                    }
                    first = false;
                }
            }
        }
    }
    if (json) {
        std::printf("],\"summary\":{\"declared\":%zu,\"dat\":%zu,\"missing\":%zu,\"unsupported\":%zu}}\n",
                    declared_only, from_dat, missing, unsupported);
    } else {
        std::printf("\n%zu taken from the declaration, %zu identified by dat, %zu files missing, %zu not checked (not a zip)\n",
                    declared_only, from_dat, missing, unsupported);
    }
    return 0;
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
    if (command != "scan" && command != "identify" && command != "pack" && command != "survey" && command != "plan") {
        std::fprintf(stderr, "unknown command: %s\n\n", command.c_str());
        print_usage();
        return 2;
    }

    std::string target;
    std::string system;
    std::vector<std::string> dat_paths;
    std::vector<std::string> pack_paths;
    bool json = false;
    bool ndjson = false;
    bool recursive = false;
    bool show_all = false;
    poniaident::Target build_target = poniaident::Target::AndroidV7a;

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--dat") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--dat needs a file\n");
                return 2;
            }
            dat_paths.push_back(argv[++i]);
        } else if (arg == "--pack") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--pack needs a file\n");
                return 2;
            }
            pack_paths.push_back(argv[++i]);
        } else if (arg == "--target") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--target needs a name\n");
                return 2;
            }
            if (!poniaident::parse_target(argv[++i], build_target)) {
                std::fprintf(stderr, "unknown target: %s\n", argv[i]);
                return 2;
            }
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--ndjson") {
            ndjson = true;
        } else if (arg == "--recursive" || arg == "-r") {
            recursive = true;
        } else if (arg == "--system") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--system needs a name\n");
                return 2;
            }
            system = argv[++i];
            if (system != "mame" && system != "fbneo") {
                std::fprintf(stderr, "unknown system: %s (mame, fbneo)\n", system.c_str());
                return 2;
            }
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

    if (command == "survey") {
        if (target.empty()) {
            std::fprintf(stderr, "survey needs a folder\n");
            return 2;
        }
        return run_survey(target, json);
    }

    if (command == "pack") {
        if (target.empty() || dat_paths.empty()) {
            std::fprintf(stderr, "pack needs an output file and at least one --dat\n\n");
            print_usage();
            return 2;
        }
        std::string pack_err;
        std::size_t written = 0;
        if (!poniaident::build_pack(dat_paths, target, written, pack_err)) {
            std::fprintf(stderr, "cannot build pack: %s\n", pack_err.c_str());
            return 1;
        }
        std::printf("wrote %s: %zu sets from %zu dat file(s)\n", target.c_str(), written,
                    dat_paths.size());
        return 0;
    }

    if (target.empty()) {
        std::fprintf(stderr, "a target is required\n\n");
        print_usage();
        return 2;
    }

    // Without an explicit dat or pack, use the answer pack that ships next to the program.
    if (dat_paths.empty() && pack_paths.empty()) {
        const std::string found = find_default_pack(argv[0]);
        if (found.empty()) {
            std::fprintf(stderr,
                         "no answer pack found next to the program (poniaident.pidb); give "
                         "--pack <file> or --dat <file>\n\n");
            print_usage();
            return 2;
        }
        pack_paths.push_back(found);
    }

    poniaident::Identifier identifier;
    identifier.set_target(build_target);
    if (!system.empty()) identifier.set_system(system);
    std::string err;
    for (const std::string& pack_path : pack_paths) {
        if (!identifier.load_pack(pack_path, err)) {
            std::fprintf(stderr, "cannot load pack %s: %s\n", pack_path.c_str(), err.c_str());
            return 1;
        }
    }
    for (const std::string& dat_path : dat_paths) {
        if (!identifier.load_dat(dat_path, err)) {
            std::fprintf(stderr, "cannot load dat %s: %s\n", dat_path.c_str(), err.c_str());
            return 1;
        }
    }

    std::vector<poniaident::Identification> results;
    std::vector<std::string> errors;

    if (command == "plan") return run_plan(target, identifier, json);

    if (command == "identify") {
        poniaident::Identification identification;
        if (!identifier.identify(target, identification, err)) {
            std::fprintf(stderr, "cannot read archive: %s\n", err.c_str());
            return 1;
        }
        if (ndjson) {
            print_ndjson_header(identifier.dats());
            print_ndjson_folder(target, {identification});
        }
        results.push_back(std::move(identification));
    } else {
        if (ndjson) print_ndjson_header(identifier.dats());
        bool readable = true;
        if (recursive || ndjson) {
            // scan_tree with one folder is the same as scan_folder; it is what lets the lines
            // appear folder by folder.
            poniaident::Identifier::FolderSink sink;
            if (ndjson) {
                sink = [](const std::string& folder,
                          const std::vector<poniaident::Identification>& folder_results) {
                    print_ndjson_folder(folder, folder_results);
                    return true;
                };
            }
            if (recursive) {
                readable = identifier.scan_tree(target, results, errors, sink);
            } else {
                readable = identifier.scan_folder(target, results, errors);
                if (readable && sink) sink(target, results);
            }
        } else {
            readable = identifier.scan_folder(target, results, errors);
        }
        if (!readable) {
            for (const std::string& message : errors) std::fprintf(stderr, "%s\n", message.c_str());
            return 1;
        }
        for (const std::string& message : errors) {
            if (ndjson) {
                std::printf("{\"type\":\"skipped\",\"error\":\"%s\"}\n", json_escape(message).c_str());
            } else {
                std::fprintf(stderr, "skipped %s\n", message.c_str());
            }
        }
    }

    if (ndjson) {
        std::size_t counts[4] = {0, 0, 0, 0};
        for (const poniaident::Identification& result : results) {
            const poniaident::Confidence level = result.candidates.empty()
                                                     ? poniaident::Confidence::unknown
                                                     : result.candidates.front().confidence;
            ++counts[static_cast<int>(level)];
        }
        std::printf("{\"type\":\"summary\",\"archives\":%zu,\"certain\":%zu,\"probable\":%zu,"
                    "\"weak\":%zu,\"unknown\":%zu}\n",
                    results.size(), counts[3], counts[2], counts[1], counts[0]);
        std::fflush(stdout);
    } else if (json) {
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
