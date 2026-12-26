// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/dependencies.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace poniaident {

std::vector<DependencyNeed> dependency_needs(const std::vector<Dependency>& deps,
                                             const std::vector<std::string>& nearby,
                                             const Identification* identification) {
    std::vector<DependencyNeed> out;
    const Candidate* best =
        identification && !identification->candidates.empty() ? &identification->candidates.front() : nullptr;
    const bool complete_as_itself =
        best && best->name_match && best->missing.empty() && !best->split_package && best->needs.empty();
    for (const Dependency& dep : deps) {
        DependencyNeed need;
        need.name = dep.name;
        need.kind = dep.kind;
        need.found = std::binary_search(nearby.begin(), nearby.end(), dep.name);
        need.needed = need.found || complete_as_itself ? "no" : (dep.kind == "bios" ? "likely" : "maybe");
        out.push_back(std::move(need));
    }
    return out;
}

std::vector<std::string> archives_near(const std::string& archive) {
    namespace fs = std::filesystem;
    const fs::path folder = fs::path(archive).parent_path();
    const fs::path root = folder.has_parent_path() ? folder.parent_path() : folder;
    std::vector<std::string> names;
    auto add_folder = [&names](const fs::path& dir) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code type_ec;
            if (!it->is_regular_file(type_ec)) continue;
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".zip" || ext == ".7z") names.push_back(romset_name(it->path().string()));
        }
    };
    add_folder(folder);
    std::error_code ec;
    for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_directory(type_ec) && it->path() != folder) add_folder(it->path());
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

}  // namespace poniaident
