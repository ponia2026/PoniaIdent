// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/collection.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace poniaident {

namespace {

// Calls `visit` for every metadata.pegasus.txt under root; stops when it returns false.
template <typename Visit>
void for_each_metadata(const std::string& root, Visit visit) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (!it->is_regular_file(type_ec)) continue;
        if (it->path().filename().string() != "metadata.pegasus.txt") continue;
        std::vector<PegasusCollection> collections;
        std::string read_error;
        if (!read_pegasus_metadata(it->path().string(), collections, read_error)) continue;
        if (!visit(it->path().parent_path(), collections)) return;
    }
}

std::string lower_extension(const fs::path& path) {
    std::string ext = path.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

}  // namespace

const char* to_string(PlanHow value) {
    switch (value) {
        case PlanHow::dat: return "dat";
        case PlanHow::missing: return "missing";
        case PlanHow::unsupported: return "unsupported";
        default: return "declared";
    }
}

bool survey_collection(const std::string& root, Survey& out, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        error = "not a folder: " + root;
        return false;
    }
    out = Survey();
    out.layout = detect_layout(root);

    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (!it->is_directory(type_ec)) continue;
        const std::string name = it->path().filename().string();
        if (name.empty()) continue;
        out.folders.push_back({name, classify_folder(name)});
    }
    std::sort(out.folders.begin(), out.folders.end(),
              [](const FolderInfo& a, const FolderInfo& b) { return a.name < b.name; });

    if (out.layout == Layout::pegasus) {
        for_each_metadata(root, [&out](const fs::path&, const std::vector<PegasusCollection>& collections) {
            ++out.pegasus.metadata_files;
            for (const PegasusCollection& collection : collections) {
                for (const PegasusGame& game : collection.games) {
                    ++out.pegasus.games;
                    if (game.declared.family.empty()) continue;
                    ++out.pegasus.declared;
                    ++out.pegasus.by_core[game.declared.core];
                }
            }
            return true;
        });
    }
    return true;
}

bool plan_collection(const std::string& root, const Identifier& identifier, const PlanSink& sink,
                     PlanSummary& summary, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        error = "not a folder: " + root;
        return false;
    }
    if (detect_layout(root) != Layout::pegasus) {
        error = "no metadata.pegasus.txt found: plan reads Pegasus collections";
        return false;
    }
    summary = PlanSummary();

    for_each_metadata(root, [&](const fs::path& base, const std::vector<PegasusCollection>& collections) {
        for (const PegasusCollection& collection : collections) {
            for (const PegasusGame& game : collection.games) {
                for (const std::string& file : game.files) {
                    const fs::path full = fs::path(file).is_absolute() ? fs::path(file) : base / file;
                    std::error_code type_ec;

                    PlanEntry entry;
                    entry.collection = collection.name;
                    entry.game = game.title;
                    entry.declared_core = game.declared.core;
                    entry.core = game.declared.core;
                    entry.path = fs::relative(full, root, type_ec).generic_string();

                    if (!fs::exists(full, type_ec)) {
                        entry.how = PlanHow::missing;
                        ++summary.missing;
                    } else if (game.declared.family == "mame" || game.declared.family.empty()) {
                        std::string identify_error;
                        if (lower_extension(full) == ".zip" &&
                            identifier.identify(full.string(), entry.identification, identify_error)) {
                            entry.how = PlanHow::dat;
                            entry.identified = true;
                            if (!entry.identification.core_choice.core.empty()) {
                                entry.core = entry.identification.core_choice.core;
                            }
                            ++summary.dat;
                        } else {
                            entry.how = PlanHow::unsupported;
                            ++summary.unsupported;
                        }
                    } else {
                        ++summary.declared;
                    }

                    if (sink && !sink(entry)) {
                        return false;
                    }
                }
            }
        }
        return true;
    });
    return true;
}

}  // namespace poniaident
