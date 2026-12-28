// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

#include "poniaident/collection.h"
#include "poniaident/declaration.h"
#include "poniaident/dependencies.h"
#include "poniaident/l3.h"
#include "poniaident/metadata.h"
#include "poniaident/identify.h"
#include "poniaident/layout.h"
#include "poniaident/pack.h"
#include "poniaident/platform.h"
#include "poniaident/resolve.h"

namespace {

constexpr const char* kVersion = "1.0.0-rc12";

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
        "  poniaident declare <root> [--table <file>] [--json]    L0: the core the front end declares\n"
        "  poniaident platform <folder|archive> [--index <file>] [--json]    L1: platform of each romset, by name only\n"
        "  poniaident resolve <folder|archive> [--pegasus-root <root>] [--max-layer 0-3] [--json]\n"
        "                    the core to run, from L0 (declaration), L1 (name), L2 (content) and L3 (real runs)\n"
        "\n"
        "options:\n"
        "  --pack <file> answer pack to match against; without --pack and --dat the\n"
        "                poniaident.pidb in $PONIA_DAT_DIR or next to the program is used\n"
        "  --l3 <file>   L3 results of real runs (dat/l3/l3_results.tsv); default l3_results.tsv\n"
        "                in $PONIA_DAT_DIR or next to the program, when present\n"
        "  --no-l3       load no L3 file at all, not even a default one\n"
        "  --dat <file>  MAME or FBNeo style xml dat to match against (may be repeated:\n"
        "                earlier sources win ties). `pack` turns dats into a pack.\n"
        "  --json        machine readable output for other programs\n"
        "  --index <f>   L1 index, text or .pidx; default romset_to_sourcefile.pidx or .tsv next to the program.\n"
        "                With an index, the JSON of scan and identify also gives every archive its\n"
        "                dependencies (needed yes/no/unknown) and the resolution from every layer\n"
        "  --write-index <f>  platform: also write the loaded index as a binary .pidx file\n"
        "  --deps <f>    platform: romset dependencies (romset<TAB>dependency<TAB>kind); a .tsv index\n"
        "                picks up romset_dependencies.tsv next to it, a .pidx carries its own\n"
        "  --table <f>   EmuELEC system table; default emuelec_systems.tsv next to the program\n"
        "  --ndjson      one JSON object per line, written folder by folder as the scan\n"
        "                goes (header, archive, folder, skipped, summary lines)\n"
        "  --recursive   scan the folder and every folder below it (-r)\n"
        "  --full-mame   offer the full MAME core (mamearcade); off by default: a set only it\n"
        "                verifies is answered with fbneo as a blind first try\n"
        "  --target <t>  build target the core advice is for: windows-x64, linux-x86_64,\n"
        "                linux-arm64, linux-armhf, android-v8a, android-v7a (default)\n"
        "  --pegasus-root <r>  resolve, scan, identify: Pegasus collection root, the source of L0 declarations\n"
        "  --max-layer <n>     resolve: use no layer above L<n> (0 declaration, 1 name, 2 content, 3 real runs)\n"
        "  --no-full-mame      resolve, and the resolution of scan / identify: the front end does not ship\n"
        "                      the full MAME core\n"
        "  --no-metadata       resolve, scan, identify: ignore the metadata.ponia.txt next to each archive\n"
        "                      (by default its x-core / x-core-default are L0 and its x-core-tested is L3)\n"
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

std::string json_missing_by(const std::vector<poniaident::Candidate::MissingRom>& roms) {
    std::string out = "[";
    for (std::size_t i = 0; i < roms.size(); ++i) {
        if (i) out += ',';
        out += "{\"name\":\"" + json_escape(roms[i].name) + "\",\"owner\":\"" + json_escape(roms[i].owner) +
               "\",\"own\":" + (roms[i].own ? "true" : "false") + ",\"bios\":" + (roms[i].bios ? "true" : "false") +
               "}";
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
        "\"missing\":%s,\"missing_by\":%s,\"needs\":%s,\"split_package\":%s,\"needs_parent\":\"%s\","
        "\"relation_only\":%s,\"dat\":\"%s\",\"crc_set_hash\":\"%s\",\"alias\":%s,\"alias_exact\":%s,"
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
        json_array(candidate.missing).c_str(), json_missing_by(candidate.missing_by).c_str(),
        json_needs(candidate.needs).c_str(),
        candidate.split_package ? "true" : "false",
        json_escape(candidate.needs_parent).c_str(),
        candidate.relation_only ? "true" : "false", json_escape(candidate.dat).c_str(),
        candidate.crc_set_hash.c_str(), candidate.alias ? "true" : "false", candidate.alias_exact ? "true" : "false",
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
        out += ",\"l3_verdict\":\"";
        out += json_escape(option.l3_verdict);
        out += "\",\"l3_ok\":";
        out += std::to_string(option.l3_ok);
        out += ",\"l3_fails\":";
        out += std::to_string(option.l3_fails);
        out += ",\"l3_scope\":\"";
        out += json_escape(option.l3_scope);
        out += "\",\"l3_targets\":";
        out += json_array(option.l3_targets);
        out += ",\"l3_other_target\":";
        out += option.l3_other_target ? "true" : "false";
        out += "}";
    }
    out += "]}";
    return out;
}

// Lower case with forward slashes, for comparing the paths two parts of the program spell differently.
std::string comparable_path(std::string text) {
    for (char& c : text) {
        if (c == '\\') c = '/';
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

// L0: the declaration of every game of a Pegasus collection, found again by archive path.
struct Declarations {
    std::string root;
    std::vector<poniaident::Declaration> list;
    std::unordered_map<std::string, std::size_t> at;

    bool load(const std::string& pegasus_root, std::string& err) {
        root = pegasus_root;
        poniaident::PegasusDeclareSummary summary;
        if (!poniaident::declare_pegasus(root, list, summary, err)) return false;
        for (std::size_t i = 0; i < list.size(); ++i) at.emplace(comparable_path(list[i].game), i);
        return true;
    }

    const poniaident::Declaration* find(const std::string& archive) const {
        namespace fs = std::filesystem;
        if (at.empty()) return nullptr;
        std::error_code ec;
        std::string relative = fs::relative(fs::path(archive), fs::path(root), ec).generic_string();
        if (ec || relative.empty() || relative.rfind("..", 0) == 0) relative = fs::path(archive).generic_string();
        auto found = at.find(comparable_path(relative));
        if (found == at.end()) found = at.find(comparable_path(fs::path(archive).generic_string()));
        return found == at.end() ? nullptr : &list[found->second];
    }
};

// The core fields of the metadata.ponia.txt next to each archive (METADATA.md), read once per folder.
struct MetadataStore {
    bool enabled = true;
    struct Folder {
        std::vector<poniaident::MetadataCores> cores;
        std::unordered_map<std::string, std::size_t> at;  // comparable full path of a game file
    };
    std::unordered_map<std::string, Folder> folders;

    static std::string key_of(const std::filesystem::path& path) {
        std::error_code ec;
        std::filesystem::path full = std::filesystem::absolute(path, ec);
        if (ec) full = path;
        return comparable_path(full.lexically_normal().generic_string());
    }

    const poniaident::MetadataCores* find(const std::string& archive) {
        namespace fs = std::filesystem;
        if (!enabled) return nullptr;
        const fs::path folder = fs::path(archive).parent_path();
        const std::string folder_key = key_of(folder.empty() ? fs::path(".") : folder);
        auto it = folders.find(folder_key);
        if (it == folders.end()) {
            Folder loaded;
            const fs::path file = (folder.empty() ? fs::path(".") : folder) / "metadata.ponia.txt";
            std::ifstream stream(file, std::ios::binary);
            if (stream) {
                std::ostringstream text;
                text << stream.rdbuf();
                poniaident::MetadataFile parsed;
                poniaident::read_metadata(text.str(), parsed);
                loaded.cores = poniaident::metadata_cores(parsed);
                for (std::size_t g = 0; g < parsed.games.size(); ++g) {
                    for (const std::string& name : parsed.games[g].files) {
                        const fs::path game = fs::path(name).is_absolute() ? fs::path(name) : file.parent_path() / name;
                        loaded.at.emplace(key_of(game), g);
                    }
                }
            }
            it = folders.emplace(folder_key, std::move(loaded)).first;
        }
        const auto found = it->second.at.find(key_of(archive));
        return found == it->second.at.end() ? nullptr : &it->second.cores[found->second];
    }
};

// Puts what a metadata file says about a game into the resolve input. A choice for the game
// (x-core of a file with a generator line) wins over a Pegasus declaration; a default only fills
// in when there is none. `holder` keeps the declaration alive while `in` points at it.
void apply_metadata(poniaident::ResolveInput& in, const poniaident::MetadataCores* meta,
                    poniaident::Declaration& holder) {
    if (!meta) return;
    in.tested = meta->tested;
    if (!meta->declared) return;
    if (in.declaration && meta->declaration.source != "metadata-game") return;
    holder = meta->declaration;
    holder.game = in.path;
    in.declaration = &holder;
}

// The members of a Resolution as JSON object members (no braces), shared by `resolve` and the
// `resolution` object of `scan` / `identify`.
std::string json_resolution_members(const poniaident::Resolution& r) {
    std::string out = "\"core\":\"" + json_escape(r.core) + "\",\"confidence\":\"" + r.confidence +
                      "\",\"points\":" + std::to_string(r.points) + ",\"decided_by\":\"" +
                      poniaident::layer_name(r.decided_by) + "\",\"reason\":" + json_message(r.reason_msg) +
                      ",\"reason_text\":\"" + json_escape(r.reason) + "\",\"notes\":" + json_messages(r.notes) +
                      ",\"l2_prefers\":\"" + json_escape(r.l2_prefers) + "\",\"layers\":[";
    for (std::size_t k = 0; k < r.layers.size(); ++k) {
        const poniaident::LayerAnswer& layer = r.layers[k];
        out += std::string(k ? "," : "") + "{\"layer\":\"" + poniaident::layer_name(layer.layer) + "\",\"used\":" +
               (layer.used ? "true" : "false") + ",\"core\":\"" + json_escape(layer.core) + "\",\"confidence\":\"" +
               layer.confidence + "\"}";
    }
    out += "],\"options\":[";
    for (std::size_t k = 0; k < r.options.size(); ++k) {
        const poniaident::ResolvedCore& o = r.options[k];
        out += std::string(k ? "," : "") + "{\"core\":\"" + json_escape(o.core) + "\",\"score\":" +
               std::to_string(o.score) + ",\"declared\":" + (o.declared ? "true" : "false") + ",\"pinned\":" +
               (o.pinned ? "true" : "false") + ",\"l1_rank\":" + std::to_string(o.l1_rank) + ",\"l1_rule\":" +
               (o.l1_rule ? "true" : "false") + ",\"l2\":\"" + o.l2 + "\",\"l3\":\"" + o.l3 + "\",\"l3_ok\":" +
               std::to_string(o.l3_ok) + ",\"l3_fails\":" + std::to_string(o.l3_fails) + ",\"l3_scope\":\"" +
               o.l3_scope + "\",\"l3_targets\":" + json_array(o.l3_targets) + ",\"l3_other_target\":" +
               (o.l3_other_target ? "true" : "false") + ",\"available\":" + (o.available ? "true" : "false") +
               ",\"first_download\":" + (o.first_download ? "true" : "false") + "}";
    }
    out += "]";
    return out;
}

// nearby_archives, kept per folder: a scan asks for the same folder once per archive.
const std::vector<poniaident::NearbyArchive>& archives_near_cached(const std::string& archive) {
    namespace fs = std::filesystem;
    static std::unordered_map<std::string, std::vector<poniaident::NearbyArchive>> cache;
    const std::string key = fs::path(archive).parent_path().generic_string();
    auto found = cache.find(key);
    if (found != cache.end()) return found->second;
    return cache.emplace(key, poniaident::nearby_archives(archive)).first->second;
}

// The romsets an archive needs (dependency_needs) as a JSON array.
std::string json_dependencies(const std::vector<poniaident::Dependency>& deps,
                              const poniaident::Identification& result) {
    if (deps.empty()) return "[]";
    const std::vector<poniaident::DependencyNeed> needs =
        poniaident::dependency_needs(deps, archives_near_cached(result.path), &result);
    std::string out = "[";
    for (std::size_t i = 0; i < needs.size(); ++i) {
        const poniaident::DependencyNeed& need = needs[i];
        out += std::string(i ? "," : "") + "{\"name\":\"" + json_escape(need.name) + "\",\"kind\":\"" + need.kind +
               "\",\"found\":" + (need.found ? "true" : "false") + ",\"found_at\":\"" + json_escape(need.found_at) +
               "\",\"needed\":\"" + need.needed + "\",\"incomplete_for\":{";
        for (std::size_t k = 0; k < need.incomplete_for.size(); ++k) {
            out += std::string(k ? "," : "") + "\"" + json_escape(need.incomplete_for[k].first) +
                   "\":" + json_array(need.incomplete_for[k].second);
        }
        out += "}}";
    }
    out += "]";
    return out;
}

// What scan and identify add to every archive when an L1 index is at hand: the romsets it needs
// (dependencies) and the one core answer from every layer (resolution).
struct Enrichment {
    const poniaident::PlatformIndex* index = nullptr;
    const Declarations* declarations = nullptr;
    const poniaident::L3Results* l3 = nullptr;
    MetadataStore* metadata = nullptr;
    poniaident::Target target = poniaident::Target::AndroidV7a;
    bool allow_full_mame = true;
};
Enrichment g_enrich;

// One archive as a JSON object; `type` is the NDJSON line type, empty for the plain document.
void print_archive_json(const poniaident::Identification& result, const char* type) {
    std::printf("{");
    if (type && *type) std::printf("\"type\":\"%s\",", type);
    // l3_key: the content key a real run of this archive is recorded under (see l3.h).
    const poniaident::L3Key key = poniaident::l3_key_for(result);
    std::printf("\"path\":\"%s\",\"dat_core\":\"%s\",\"entries\":%zu,\"archive_hash\":\"%s\","
                "\"is_bios\":%s,\"bundled_bios\":%s,"
                "\"l3_key\":{\"romset\":\"%s\",\"hash_algo\":\"%s\",\"hash\":\"%s\"},\"core_choice\":%s,"
                "\"candidates\":[",
                json_escape(result.path).c_str(), json_escape(result.dat_core).c_str(),
                result.entry_count, result.archive_hash.c_str(), result.is_bios ? "true" : "false",
                result.bundled_bios ? "true" : "false", json_escape(key.romset).c_str(),
                key.hash_algo.c_str(), key.hash.c_str(), json_core_choice(result.core_choice).c_str());
    for (std::size_t c = 0; c < result.candidates.size(); ++c) {
        if (c) std::printf(",");
        print_candidate_json(result.candidates[c]);
    }
    std::printf("]");
    if (g_enrich.index) {
        const poniaident::Platform platform = g_enrich.index->classify(result.path);
        poniaident::ResolveInput in;
        in.path = result.path;
        in.target = g_enrich.target;
        in.allow_full_mame = g_enrich.allow_full_mame;
        in.declaration = g_enrich.declarations ? g_enrich.declarations->find(result.path) : nullptr;
        in.platform = &platform;
        in.identification = &result;
        in.l3 = g_enrich.l3 && !g_enrich.l3->empty() ? g_enrich.l3 : nullptr;
        poniaident::Declaration from_metadata;
        if (g_enrich.metadata) apply_metadata(in, g_enrich.metadata->find(result.path), from_metadata);
        const poniaident::Resolution resolution = poniaident::resolve_core(in);
        std::printf(",\"dependencies\":%s,\"resolution\":{%s}",
                    json_dependencies(g_enrich.index->dependencies(result.path), result).c_str(),
                    json_resolution_members(resolution).c_str());
    }
    std::printf("}");
}

// The L3 files this run loaded, so a reordered core list can always be traced to its source.
std::vector<std::string> g_l3_sources;

void print_json(const std::vector<poniaident::Identification>& results,
                const std::vector<std::string>& dats) {
    std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"dats\":%s,\"l3_sources\":%s,\"archives\":[", kVersion,
                json_array(dats).c_str(), json_array(g_l3_sources).c_str());
    for (std::size_t i = 0; i < results.size(); ++i) {
        if (i) std::printf(",");
        print_archive_json(results[i], nullptr);
    }
    std::printf("]}\n");
}

// Line oriented output for a front end that wants to show progress: one JSON object per line,
// flushed as soon as it is known. Lines are typed: header, archive, folder, skipped, summary.
void print_ndjson_header(const std::vector<std::string>& dats) {
    std::printf("{\"type\":\"header\",\"tool\":\"poniaident\",\"version\":\"%s\",\"dats\":%s,\"l3_sources\":%s}\n",
                kVersion, json_array(dats).c_str(), json_array(g_l3_sources).c_str());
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

// A data file installed together with the program (answer pack, L1 index, EmuELEC table, L3
// results): in the folder PONIA_DAT_DIR names, then next to the executable, then in the current
// folder. Empty when there is none. Data never lives at a path compiled into the program.
std::string find_default_file(const char* argv0, const std::string& name) {
    const std::string program = argv0 ? argv0 : "";
    const std::size_t slash = program.find_last_of("/\\");
    const std::string folder = slash == std::string::npos ? std::string() : program.substr(0, slash + 1);
    std::vector<std::string> candidates;
    if (const char* dir = std::getenv("PONIA_DAT_DIR")) {
        std::string base = dir;
        if (!base.empty()) {
            if (base.back() != '/' && base.back() != '\\') base += '/';
            candidates.push_back(base + name);
        }
    }
    candidates.push_back(folder + name);
    candidates.push_back(name);
    for (const std::string& candidate : candidates) {
        if (file_exists(candidate)) return candidate;
    }
    return std::string();
}

std::string find_default_pack(const char* argv0) { return find_default_file(argv0, "poniaident.pidb"); }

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
    poniaident::Survey survey;
    std::string err;
    if (!poniaident::survey_collection(root, survey, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    const char* kind_names[] = {"infrastructure", "arcade_dat", "arcade_open", "other_system", "unknown"};
    const poniaident::PegasusSurvey& pegasus = survey.pegasus;

    if (json) {
        std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"layout\":\"%s\",\"folders\":[", kVersion,
                    poniaident::to_string(survey.layout));
        for (std::size_t i = 0; i < survey.folders.size(); ++i) {
            const poniaident::FolderInfo& row = survey.folders[i];
            if (i) std::printf(",");
            std::printf("{\"name\":\"%s\",\"kind\":\"%s\",\"system\":\"%s\",\"dat_family\":\"%s\"}",
                        json_escape(row.name).c_str(), kind_names[static_cast<int>(row.klass.kind)],
                        json_escape(row.klass.system).c_str(), json_escape(row.klass.dat_family).c_str());
        }
        std::printf("],\"pegasus\":{\"metadata_files\":%zu,\"games\":%zu,\"declared\":%zu,\"cores\":{",
                    pegasus.metadata_files, pegasus.games, pegasus.declared);
        bool first = true;
        for (const auto& item : pegasus.by_core) {
            std::printf("%s\"%s\":%zu", first ? "" : ",", json_escape(item.first).c_str(), item.second);
            first = false;
        }
        std::printf("}}}\n");
        return 0;
    }

    std::printf("layout: %s\n\n", poniaident::to_string(survey.layout));
    std::printf("%-24s %-15s %-14s %s\n", "FOLDER", "KIND", "SYSTEM", "DAT");
    for (const poniaident::FolderInfo& row : survey.folders) {
        std::printf("%-24s %-15s %-14s %s\n", row.name.c_str(), kind_names[static_cast<int>(row.klass.kind)],
                    row.klass.system.empty() ? "-" : row.klass.system.c_str(),
                    row.klass.dat_family.empty() ? "-" : row.klass.dat_family.c_str());
    }
    if (survey.layout == poniaident::Layout::pegasus) {
        std::printf("\n%zu metadata files, %zu games, %zu declare a core\n", pegasus.metadata_files, pegasus.games,
                    pegasus.declared);
        for (const auto& item : pegasus.by_core) std::printf("  %-18s %zu\n", item.first.c_str(), item.second);
    }
    return 0;
}

// Each Pegasus game answered from what the collection declares; see plan_collection.
int run_plan(const std::string& root, const poniaident::Identifier& identifier, bool json) {
    bool first = true;
    if (json) {
        std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"games\":[", kVersion);
    }
    const poniaident::PlanSink sink = [&](const poniaident::PlanEntry& entry) {
        if (json) {
            std::printf("%s{\"collection\":\"%s\",\"game\":\"%s\",\"path\":\"%s\",\"declared\":\"%s\","
                        "\"how\":\"%s\",\"core\":\"%s\"",
                        first ? "" : ",", json_escape(entry.collection).c_str(), json_escape(entry.game).c_str(),
                        json_escape(entry.path).c_str(), json_escape(entry.declared_core).c_str(),
                        poniaident::to_string(entry.how), json_escape(entry.core).c_str());
            if (entry.identified) {
                std::printf(",\"identification\":");
                print_archive_json(entry.identification, nullptr);
            }
            std::printf("}");
        } else {
            std::string detail;
            if (entry.identified && !entry.identification.candidates.empty()) {
                const poniaident::Candidate& best = entry.identification.candidates.front();
                detail = best.set + " " + poniaident::to_string(best.confidence);
            }
            std::printf("%-12s %-14s %-24s %s %s\n", poniaident::to_string(entry.how),
                        entry.core.empty() ? "-" : entry.core.c_str(), entry.collection.c_str(),
                        entry.path.c_str(), detail.c_str());
        }
        first = false;
        return true;
    };

    poniaident::PlanSummary summary;
    std::string err;
    if (!poniaident::plan_collection(root, identifier, sink, summary, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    if (json) {
        std::printf("],\"summary\":{\"declared\":%zu,\"dat\":%zu,\"missing\":%zu,\"unsupported\":%zu}}\n",
                    summary.declared, summary.dat, summary.missing, summary.unsupported);
    } else {
        std::printf("\n%zu taken from the declaration, %zu identified by dat, %zu files missing, "
                    "%zu not checked (not a zip)\n",
                    summary.declared, summary.dat, summary.missing, summary.unsupported);
    }
    return 0;
}

void print_declaration_json(const poniaident::Declaration& d) {
    std::printf("{\"system\":\"%s\",\"game\":\"%s\",\"core\":\"%s\",\"candidates\":[", json_escape(d.system).c_str(),
                json_escape(d.game).c_str(), json_escape(d.core).c_str());
    for (std::size_t i = 0; i < d.candidates.size(); ++i) {
        std::printf("%s\"%s\"", i ? "," : "", json_escape(d.candidates[i]).c_str());
    }
    std::printf("],\"source\":\"%s\",\"confidence\":\"%s\",\"version_tag\":\"%s\",\"ambiguous\":%s}",
                json_escape(d.source).c_str(), json_escape(d.confidence).c_str(), json_escape(d.version_tag).c_str(),
                d.ambiguous ? "true" : "false");
}

// L0: what the front end itself says. Pegasus names a core per collection or game; an EmuELEC
// drive only has folder names, which are matched against every release's system list.
int run_declare(const std::string& root, const std::string& table_path, bool json) {
    std::vector<poniaident::Declaration> declarations;
    std::string err;
    const poniaident::Layout layout = poniaident::detect_layout(root);
    std::string extra_json;
    std::string extra_text;
    std::vector<std::string> problems;
    bool complete = true;

    if (layout == poniaident::Layout::pegasus) {
        poniaident::PegasusDeclareSummary summary;
        if (!poniaident::declare_pegasus(root, declarations, summary, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        problems = summary.problems;
        complete = summary.complete;
        extra_text = std::to_string(summary.games) + " games, " + std::to_string(summary.declared) +
                     " declare a core, " + std::to_string(summary.undeclared) + " declare nothing";
        extra_json = "\"games\":" + std::to_string(summary.games) + ",\"declared\":" + std::to_string(summary.declared) +
                     ",\"undeclared\":" + std::to_string(summary.undeclared);
    } else if (layout == poniaident::Layout::emuelec) {
        poniaident::EmuelecTable table;
        if (!table.load_tsv(table_path, err)) {
            std::fprintf(stderr, "cannot load EmuELEC table: %s\n", err.c_str());
            return 1;
        }
        poniaident::EmuelecResult result;
        if (!poniaident::declare_emuelec(root, table, result, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        declarations = result.declarations;
        problems = result.problems;
        std::string tied;
        for (const std::string& tag : result.tied_tags) tied += (tied.empty() ? "" : ",") + tag;
        extra_text = "release " + (result.version_tag.empty() ? std::string("unknown") : result.version_tag) + " (" +
                     result.confidence + (result.tied_tags.size() > 1 ? ", tied: " + tied : std::string()) + "), " +
                     std::to_string(result.ignored.size()) + " folders are no system of any release";
        extra_json = "\"version_tag\":\"" + json_escape(result.version_tag) + "\",\"confidence\":\"" + result.confidence +
                     "\",\"tied\":\"" + json_escape(tied) + "\",\"ignored\":" + std::to_string(result.ignored.size());
    } else {
        // A plain folder of roms is a normal answer, not an error: the front end declares nothing,
        // and the caller goes on with L1 / L2. Only a path that is no folder at all fails.
        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec)) {
            std::fprintf(stderr, "not a folder: %s\n", root.c_str());
            return 1;
        }
        extra_text = "no Pegasus or EmuELEC definition here (layout bare): nothing is declared";
        extra_json = "\"declares\":false";
    }

    if (json) {
        std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"layout\":\"%s\",%s,\"declarations\":[", kVersion,
                    poniaident::to_string(layout), extra_json.c_str());
        for (std::size_t i = 0; i < declarations.size(); ++i) {
            if (i) std::printf(",");
            print_declaration_json(declarations[i]);
        }
        std::printf("],\"complete\":%s,\"problems\":[", complete ? "true" : "false");
        for (std::size_t i = 0; i < problems.size(); ++i) {
            std::printf("%s\"%s\"", i ? "," : "", json_escape(problems[i]).c_str());
        }
        std::printf("]}\n");
        return 0;
    }
    std::printf("%-8s %-10s %-24s %-14s %s\n", "CONF", "SOURCE", "SYSTEM", "CORE", "GAME / CANDIDATES");
    for (const poniaident::Declaration& d : declarations) {
        std::string tail = d.game;
        if (tail.empty()) {
            for (const std::string& core : d.candidates) tail += (tail.empty() ? "" : ",") + core;
            if (d.ambiguous) tail += " (ambiguous)";
        }
        std::printf("%-8s %-10.10s %-24s %-14s %s\n", d.confidence.c_str(), d.source.c_str(), d.system.c_str(),
                    d.core.empty() ? "-" : d.core.c_str(), tail.c_str());
    }
    std::printf("\n%zu declarations; %s\n", declarations.size(), extra_text.c_str());
    if (!complete) std::printf("warning: the folder walk stopped early; the list above is partial\n");
    for (const std::string& problem : problems) std::printf("warning: %s\n", problem.c_str());
    return 0;
}

// L1: the platform of every archive under `target`, from file names only.
int run_platform(const std::string& target, const std::string& index_path, const std::vector<std::string>& deps_paths,
                 const std::string& write_path, bool json) {
    poniaident::PlatformIndex index;
    std::string err;
    const auto load_started = std::chrono::steady_clock::now();
    if (!index.load_file(index_path, err)) {
        std::fprintf(stderr, "cannot load platform index: %s\n", err.c_str());
        return 1;
    }
    for (const std::string& deps_path : deps_paths) {
        if (!index.load_dependencies_tsv(deps_path, err)) {
            std::fprintf(stderr, "cannot load dependencies: %s\n", err.c_str());
            return 1;
        }
    }
    const double load_millis =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - load_started).count();
    if (!write_path.empty() && !index.save_binary(write_path, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }

    namespace fs = std::filesystem;
    std::vector<std::string> names;
    std::error_code ec;
    if (fs::is_directory(target, ec)) {
        for (fs::recursive_directory_iterator it(target, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code type_ec;
            if (!it->is_regular_file(type_ec)) continue;
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".zip" || ext == ".7z") names.push_back(it->path().string());
        }
    } else {
        names.push_back(target);
    }

    // Only the lookup is timed: the point of this layer is that it costs nothing per file.
    std::vector<const poniaident::Platform*> answers;
    answers.reserve(names.size());
    const auto started = std::chrono::steady_clock::now();
    for (const std::string& name : names) answers.push_back(&index.classify(name));
    const double millis = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();

    std::map<std::string, std::size_t> by_bucket;
    for (const poniaident::Platform* answer : answers) ++by_bucket[answer->bucket];

    if (json) {
        std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"index_size\":%zu,\"dependency_count\":%zu,"
                    "\"load_ms\":%.3f,\"lookup_ms\":%.3f,\"archives\":[",
                    kVersion, index.size(), index.dependency_count(), load_millis, millis);
        for (std::size_t i = 0; i < names.size(); ++i) {
            const poniaident::Platform& a = *answers[i];
            std::printf("%s{\"romset\":\"%s\",\"platform\":\"%s\",\"bucket\":\"%s\",\"system\":\"%s\",\"sourcefile\":\"%s\","
                        "\"coarse\":%s,\"cores\":[",
                        i ? "," : "", json_escape(poniaident::romset_name(names[i])).c_str(),
                        json_escape(a.platform).c_str(), a.bucket.c_str(), json_escape(a.system).c_str(),
                        json_escape(a.sourcefile).c_str(), a.coarse ? "true" : "false");
            for (std::size_t c = 0; c < a.cores.size(); ++c) std::printf("%s\"%s\"", c ? "," : "", a.cores[c].c_str());
            std::printf("],\"dependencies\":[");
            const std::vector<poniaident::Dependency> deps = index.dependencies(names[i]);
            for (std::size_t d = 0; d < deps.size(); ++d) {
                std::printf("%s{\"name\":\"%s\",\"kind\":\"%s\"}", d ? "," : "", json_escape(deps[d].name).c_str(),
                            deps[d].kind.c_str());
            }
            std::printf("]}");
        }
        std::printf("],\"buckets\":{");
        bool first = true;
        for (const auto& item : by_bucket) {
            std::printf("%s\"%s\":%zu", first ? "" : ",", item.first.c_str(), item.second);
            first = false;
        }
        std::printf("}}\n");
        return 0;
    }

    std::printf("%-28s %-10s %-30s %-32s %s\n", "ROMSET", "BUCKET", "PLATFORM", "CORES (try in order)", "NEEDS");
    for (std::size_t i = 0; i < names.size(); ++i) {
        const poniaident::Platform& a = *answers[i];
        std::string platform = a.platform.empty() ? "-" : a.platform;
        if (a.coarse) platform += " (coarse)";
        std::string cores;
        for (const std::string& core : a.cores) cores += (cores.empty() ? "" : ",") + core;
        std::string needs;
        for (const poniaident::Dependency& dep : index.dependencies(names[i])) {
            needs += (needs.empty() ? "" : ",") + dep.name + " (" + dep.kind + ")";
        }
        std::printf("%-28s %-10s %-30s %-32s %s\n", poniaident::romset_name(names[i]).c_str(), a.bucket.c_str(),
                    platform.c_str(), cores.empty() ? "-" : cores.c_str(), needs.empty() ? "-" : needs.c_str());
    }
    std::printf("\n%zu archives looked up in %.3f ms; index of %zu romsets and %zu dependencies loaded in %.3f ms:",
                names.size(), millis, index.size(), index.dependency_count(), load_millis);
    for (const auto& item : by_bucket) std::printf(" %s=%zu", item.first.c_str(), item.second);
    std::printf("\n");
    return 0;
}

struct ResolveSetup {
    std::string pegasus_root;  // L0 source; empty = no declarations
    std::string index_path;
    std::vector<std::string> pack_paths;
    std::vector<std::string> dat_paths;
    std::vector<std::string> l3_paths;
    bool no_l3 = false;
    int max_layer = 3;
    bool allow_full_mame = true;
    bool read_metadata = true;  // metadata.ponia.txt next to each archive
    poniaident::Target target = poniaident::Target::AndroidV8a;
    bool json = false;
};

int run_resolve(const std::string& target_path, const char* argv0, const ResolveSetup& setup) {
    namespace fs = std::filesystem;
    std::string err;

    std::vector<std::string> names;
    std::error_code ec;
    if (fs::is_directory(target_path, ec)) {
        for (fs::recursive_directory_iterator it(target_path, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code type_ec;
            if (!it->is_regular_file(type_ec)) continue;
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".zip" || ext == ".7z") names.push_back(it->path().string());
        }
    } else {
        names.push_back(target_path);
    }

    // L0: the declaration of each game, from the Pegasus definition files.
    Declarations declarations;
    if (!setup.pegasus_root.empty() && !declarations.load(setup.pegasus_root, err)) {
        std::fprintf(stderr, "cannot read the Pegasus definitions: %s\n", err.c_str());
        return 1;
    }
    // L0 and per-game L3: the metadata.ponia.txt next to each archive.
    MetadataStore metadata;
    metadata.enabled = setup.read_metadata;

    // L1: the romset name index.
    poniaident::PlatformIndex index;
    if (setup.max_layer >= 1) {
        std::string index_path = setup.index_path;
        if (index_path.empty()) index_path = find_default_file(argv0, "romset_to_sourcefile.pidx");
        if (index_path.empty()) index_path = find_default_file(argv0, "romset_to_sourcefile.tsv");
        if (index_path.empty()) {
            std::fprintf(stderr, "no platform index found next to the program; give --index <file>\n");
            return 2;
        }
        if (!index.load_file(index_path, err)) {
            std::fprintf(stderr, "cannot load platform index: %s\n", err.c_str());
            return 1;
        }
    }

    // L2: the answer pack. The full MAME core is always asked for here; whether the front end
    // may use it is decided once, by resolve_core.
    poniaident::Identifier identifier;
    if (setup.max_layer >= 2) {
        identifier.set_target(setup.target);
        identifier.set_use_full_mame(true);
        std::vector<std::string> pack_paths = setup.pack_paths;
        if (pack_paths.empty() && setup.dat_paths.empty()) {
            const std::string found = find_default_pack(argv0);
            if (found.empty()) {
                std::fprintf(stderr, "no answer pack found next to the program (poniaident.pidb); give --pack <file>\n");
                return 2;
            }
            pack_paths.push_back(found);
        }
        for (const std::string& pack_path : pack_paths) {
            if (!identifier.load_pack(pack_path, err)) {
                std::fprintf(stderr, "cannot load pack %s: %s\n", pack_path.c_str(), err.c_str());
                return 1;
            }
        }
        for (const std::string& dat_path : setup.dat_paths) {
            if (!identifier.load_dat(dat_path, err)) {
                std::fprintf(stderr, "cannot load dat %s: %s\n", dat_path.c_str(), err.c_str());
                return 1;
            }
        }
    }

    // L3: the results of real runs, loaded here and not into the identifier, so that resolve_core
    // is the only place that reads them.
    poniaident::L3Results l3;
    if (setup.max_layer >= 3 && !setup.no_l3) {
        std::vector<std::string> l3_paths = setup.l3_paths;
        if (l3_paths.empty()) {
            const std::string found = find_default_file(argv0, "l3_results.tsv");
            if (!found.empty()) l3_paths.push_back(found);
        }
        for (const std::string& path : l3_paths) {
            if (!l3.load_tsv(path, err)) {
                std::fprintf(stderr, "cannot load L3 results %s: %s\n", path.c_str(), err.c_str());
                return 1;
            }
        }
    }

    struct Answer {
        std::string path;
        std::string error;  // the archive could not be read for L2
        poniaident::Platform platform;
        poniaident::Resolution resolution;
    };
    std::vector<Answer> answers;
    answers.reserve(names.size());
    for (const std::string& name : names) {
        Answer answer;
        answer.path = name;
        poniaident::ResolveInput in;
        in.path = name;
        in.target = setup.target;
        in.max_layer = static_cast<poniaident::Layer>(setup.max_layer);
        in.allow_full_mame = setup.allow_full_mame;
        in.declaration = declarations.find(name);
        if (setup.max_layer >= 1) {
            answer.platform = index.classify(name);
            in.platform = &answer.platform;
        }
        poniaident::Identification identification;
        if (setup.max_layer >= 2) {
            std::string identify_error;
            if (identifier.identify(name, identification, identify_error)) {
                in.identification = &identification;
            } else {
                answer.error = identify_error;
            }
        }
        if (!l3.empty()) in.l3 = &l3;
        poniaident::Declaration from_metadata;
        apply_metadata(in, metadata.find(name), from_metadata);
        answer.resolution = poniaident::resolve_core(in);
        answers.push_back(std::move(answer));
    }

    if (setup.json) {
        std::printf("{\"tool\":\"poniaident\",\"version\":\"%s\",\"max_layer\":\"L%d\",\"target\":\"%s\","
                    "\"archives\":[",
                    kVersion, setup.max_layer, poniaident::target_name(setup.target));
        for (std::size_t i = 0; i < answers.size(); ++i) {
            const Answer& answer = answers[i];
            std::printf("%s{\"path\":\"%s\",\"romset\":\"%s\",", i ? "," : "", json_escape(answer.path).c_str(),
                        json_escape(poniaident::romset_name(answer.path)).c_str());
            if (!answer.error.empty()) std::printf("\"error\":\"%s\",", json_escape(answer.error).c_str());
            std::printf("%s}", json_resolution_members(answer.resolution).c_str());
        }
        std::printf("]}\n");
        return 0;
    }

    std::printf("%-30s %-14s %-7s %-3s %-14s %-14s %-14s %s\n", "ARCHIVE", "CORE", "SURE", "BY", "L0", "L1", "L2", "L3");
    std::map<std::string, std::size_t> by_confidence;
    for (const Answer& answer : answers) {
        const poniaident::Resolution& r = answer.resolution;
        ++by_confidence[r.confidence];
        auto layer_core = [&r](std::size_t k) {
            return r.layers[k].core.empty() ? std::string("-") : r.layers[k].core;
        };
        std::printf("%-30s %-14s %-7s %-3s %-14s %-14s %-14s %s\n", short_name(answer.path).c_str(),
                    r.core.empty() ? "-" : r.core.c_str(), r.confidence.c_str(), poniaident::layer_name(r.decided_by),
                    layer_core(0).c_str(), layer_core(1).c_str(), layer_core(2).c_str(), layer_core(3).c_str());
        if (!answer.error.empty()) std::fprintf(stderr, "  %s: %s\n", short_name(answer.path).c_str(), answer.error.c_str());
    }
    std::printf("\n%zu archives, layers up to L%d:", answers.size(), setup.max_layer);
    for (const auto& item : by_confidence) std::printf(" %s=%zu", item.first.c_str(), item.second);
    std::printf("\n");
    return 0;
}

// Paths, arguments and output are UTF-8 everywhere. On Windows that depends on the manifest built
// into the executable (activeCodePage UTF-8); when the system ignores it (Windows 10 before 1903),
// say so once instead of silently mangling every non-ASCII path.
void prepare_console() {
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    if (GetACP() != CP_UTF8) {
        std::fprintf(stderr,
                     "warning: this Windows does not run programs in UTF-8 (needs Windows 10 1903 or "
                     "later); paths with non-ASCII characters may not be found\n");
    }
#endif
}

}  // namespace

int main(int argc, char** argv) {
    prepare_console();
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
    if (command != "scan" && command != "identify" && command != "pack" && command != "survey" && command != "plan" &&
        command != "declare" && command != "platform" && command != "resolve") {
        std::fprintf(stderr, "unknown command: %s\n\n", command.c_str());
        print_usage();
        return 2;
    }

    std::string target;
    std::string system;
    std::string index_path;
    std::string write_index_path;
    std::string table_path;
    std::vector<std::string> deps_paths;
    std::vector<std::string> dat_paths;
    std::vector<std::string> pack_paths;
    std::vector<std::string> l3_paths;
    bool no_l3 = false;
    bool json = false;
    bool ndjson = false;
    bool recursive = false;
    bool show_all = false;
    bool full_mame = false;
    poniaident::Target build_target = poniaident::Target::AndroidV7a;
    bool target_given = false;
    std::string pegasus_root;
    int max_layer = 3;
    bool no_full_mame = false;
    bool no_metadata = false;

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--pegasus-root") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--pegasus-root needs a folder\n");
                return 2;
            }
            pegasus_root = argv[++i];
        } else if (arg == "--max-layer") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--max-layer needs a number from 0 to 3\n");
                return 2;
            }
            const std::string value = argv[++i];
            if (value.size() != 1 || value[0] < '0' || value[0] > '3') {
                std::fprintf(stderr, "--max-layer is 0, 1, 2 or 3 (L0 declaration .. L3 real runs): %s\n", value.c_str());
                return 2;
            }
            max_layer = value[0] - '0';
        } else if (arg == "--no-full-mame") {
            no_full_mame = true;
        } else if (arg == "--no-metadata") {
            no_metadata = true;
        } else if (arg == "--dat") {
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
        } else if (arg == "--l3") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--l3 needs a file\n");
                return 2;
            }
            l3_paths.push_back(argv[++i]);
        } else if (arg == "--no-l3") {
            no_l3 = true;
        } else if (arg == "--index") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--index needs a file\n");
                return 2;
            }
            index_path = argv[++i];
        } else if (arg == "--deps") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--deps needs a file\n");
                return 2;
            }
            deps_paths.push_back(argv[++i]);
        } else if (arg == "--write-index") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--write-index needs a file\n");
                return 2;
            }
            write_index_path = argv[++i];
        } else if (arg == "--table") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--table needs a file\n");
                return 2;
            }
            table_path = argv[++i];
        } else if (arg == "--target") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--target needs a name\n");
                return 2;
            }
            if (!poniaident::parse_target(argv[++i], build_target)) {
                std::fprintf(stderr, "unknown target: %s\n", argv[i]);
                return 2;
            }
            target_given = true;
        } else if (arg == "--full-mame") {
            full_mame = true;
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

    if (command == "resolve") {
        if (target.empty()) {
            std::fprintf(stderr, "resolve needs a folder or an archive\n");
            return 2;
        }
        if (no_l3 && !l3_paths.empty()) {
            std::fprintf(stderr, "--no-l3 cannot be combined with --l3\n");
            return 2;
        }
        ResolveSetup setup;
        setup.pegasus_root = pegasus_root;
        setup.index_path = index_path;
        setup.pack_paths = pack_paths;
        setup.dat_paths = dat_paths;
        setup.l3_paths = l3_paths;
        setup.no_l3 = no_l3;
        setup.max_layer = max_layer;
        setup.allow_full_mame = !no_full_mame;
        setup.read_metadata = !no_metadata;
        // The other commands advise the smallest build; a resolution asks for the build it is for,
        // and a 64-bit one unless told otherwise.
        if (target_given) setup.target = build_target;
        setup.json = json;
        return run_resolve(target, argv[0], setup);
    }

    if (command == "declare" || command == "platform") {
        if (target.empty()) {
            std::fprintf(stderr, "%s needs a folder\n", command.c_str());
            return 2;
        }
        if (command == "declare") {
            if (table_path.empty()) table_path = find_default_file(argv[0], "emuelec_systems.tsv");
            return run_declare(target, table_path, json);
        }
        if (index_path.empty()) index_path = find_default_file(argv[0], "romset_to_sourcefile.pidx");
        if (index_path.empty()) index_path = find_default_file(argv[0], "romset_to_sourcefile.tsv");
        if (index_path.empty()) {
            std::fprintf(stderr, "no platform index found next to the program; give --index <file>\n");
            return 2;
        }
        // A text index has its dependencies in a file of their own next to it (a .pidx carries them).
        const bool text_index = index_path.size() > 4 && index_path.compare(index_path.size() - 4, 4, ".tsv") == 0;
        if (deps_paths.empty() && text_index) {
            const std::size_t slash = index_path.find_last_of("/\\");
            const std::string sibling =
                (slash == std::string::npos ? std::string() : index_path.substr(0, slash + 1)) + "romset_dependencies.tsv";
            if (file_exists(sibling)) deps_paths.push_back(sibling);
        }
        return run_platform(target, index_path, deps_paths, write_index_path, json);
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
    identifier.set_use_full_mame(full_mame);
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
    // L3 results are an extra: the default file is used when present, never required, and --no-l3
    // turns it off entirely. Every file that was loaded is named in the JSON output.
    if (no_l3 && !l3_paths.empty()) {
        std::fprintf(stderr, "--no-l3 cannot be combined with --l3\n");
        return 2;
    }
    if (!no_l3 && l3_paths.empty()) {
        const std::string found = find_default_file(argv[0], "l3_results.tsv");
        if (!found.empty()) l3_paths.push_back(found);
    }
    // The same results once more for the resolution below, which reads them on its own.
    static poniaident::L3Results enrich_l3;
    for (const std::string& l3_path : l3_paths) {
        if (!identifier.load_l3(l3_path, err) || !enrich_l3.load_tsv(l3_path, err)) {
            std::fprintf(stderr, "cannot load L3 results %s: %s\n", l3_path.c_str(), err.c_str());
            return 1;
        }
        g_l3_sources.push_back(l3_path);
    }

    // With an L1 index at hand (--index, or next to the program), every archive in the JSON also
    // carries the romsets it needs and the one answer from every layer (L0 with --pegasus-root).
    static poniaident::PlatformIndex enrich_index;
    static Declarations enrich_declarations;
    {
        std::string path = index_path;
        if (path.empty()) path = find_default_file(argv[0], "romset_to_sourcefile.pidx");
        if (path.empty()) path = find_default_file(argv[0], "romset_to_sourcefile.tsv");
        if (!path.empty()) {
            if (!enrich_index.load_file(path, err)) {
                std::fprintf(stderr, "cannot load platform index: %s\n", err.c_str());
                return 1;
            }
            const bool text_index = path.size() > 4 && path.compare(path.size() - 4, 4, ".tsv") == 0;
            std::vector<std::string> deps = deps_paths;
            if (deps.empty() && text_index) {
                const std::size_t slash = path.find_last_of("/\\");
                const std::string sibling =
                    (slash == std::string::npos ? std::string() : path.substr(0, slash + 1)) + "romset_dependencies.tsv";
                if (file_exists(sibling)) deps.push_back(sibling);
            }
            for (const std::string& deps_path : deps) {
                if (!enrich_index.load_dependencies_tsv(deps_path, err)) {
                    std::fprintf(stderr, "cannot load dependencies: %s\n", err.c_str());
                    return 1;
                }
            }
            g_enrich.index = &enrich_index;
        }
        if (!pegasus_root.empty()) {
            if (!enrich_declarations.load(pegasus_root, err)) {
                std::fprintf(stderr, "cannot read the Pegasus definitions: %s\n", err.c_str());
                return 1;
            }
            g_enrich.declarations = &enrich_declarations;
        }
        static MetadataStore enrich_metadata;
        enrich_metadata.enabled = !no_metadata;
        g_enrich.metadata = &enrich_metadata;
        g_enrich.l3 = &enrich_l3;
        g_enrich.target = build_target;
        g_enrich.allow_full_mame = !no_full_mame;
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
