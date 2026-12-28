// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/dependencies.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_set>

#include "zip_reader.h"

namespace poniaident {
namespace {

bool complete_as_itself(const Identification* identification) {
    const Candidate* best =
        identification && !identification->candidates.empty() ? &identification->candidates.front() : nullptr;
    return best && best->name_match && best->missing.empty() && !best->split_package && best->needs.empty();
}

DependencyNeed need_of(const Dependency& dep, const std::string* found_at, bool complete,
                       const Identification* identification) {
    DependencyNeed need;
    need.name = dep.name;
    need.kind = dep.kind;
    need.found = found_at != nullptr;
    if (found_at) need.found_at = *found_at;
    need.needed = need.found || complete ? "no" : (dep.kind == "bios" ? "likely" : "maybe");
    if (need.found && identification) {
        // The zip found may be in another folder than the archive, where L2 did not look: read its
        // directory (no rom is decompressed) and keep what it lacks.
        ZipArchive zip;
        std::string err;
        std::unordered_set<std::uint64_t> held;
        if (read_zip(need.found_at, zip, err)) {
            for (const ZipEntry& entry : zip.entries) held.insert((entry.size << 32) ^ entry.crc);
        }
        // One answer per core: the best candidate of each dat speaks for that core.
        std::vector<std::string> seen;
        for (const Candidate& candidate : identification->candidates) {
            if (candidate.dat.empty() || std::find(seen.begin(), seen.end(), candidate.dat) != seen.end()) continue;
            seen.push_back(candidate.dat);
            std::vector<std::string> roms;
            for (const Candidate::MissingRom& rom : candidate.unsupplied) {
                if (rom.owner != dep.name || held.count((rom.size << 32) ^ rom.crc)) continue;
                if (std::find(roms.begin(), roms.end(), rom.name) == roms.end()) {
                    roms.push_back(rom.name);
                }
            }
            if (!roms.empty()) need.incomplete_for.emplace_back(candidate.dat, std::move(roms));
        }
    }
    return need;
}

}  // namespace

std::vector<DependencyNeed> dependency_needs(const std::vector<Dependency>& deps,
                                             const std::vector<std::string>& nearby,
                                             const Identification* identification) {
    std::vector<DependencyNeed> out;
    const bool complete = complete_as_itself(identification);
    static const std::string kNoPath;
    for (const Dependency& dep : deps) {
        const bool found = std::binary_search(nearby.begin(), nearby.end(), dep.name);
        out.push_back(need_of(dep, found ? &kNoPath : nullptr, complete, identification));
    }
    return out;
}

std::vector<DependencyNeed> dependency_needs(const std::vector<Dependency>& deps,
                                             const std::vector<NearbyArchive>& nearby,
                                             const Identification* identification) {
    std::vector<DependencyNeed> out;
    const bool complete = complete_as_itself(identification);
    for (const Dependency& dep : deps) {
        const auto it = std::lower_bound(nearby.begin(), nearby.end(), dep.name,
                                         [](const NearbyArchive& a, const std::string& name) { return a.name < name; });
        const bool found = it != nearby.end() && it->name == dep.name;
        out.push_back(need_of(dep, found ? &it->path : nullptr, complete, identification));
    }
    return out;
}

std::vector<NearbyArchive> nearby_archives(const std::string& archive) {
    namespace fs = std::filesystem;
    const fs::path folder = fs::path(archive).parent_path();
    const fs::path root = folder.has_parent_path() ? folder.parent_path() : folder;
    std::vector<NearbyArchive> found;
    auto add_folder = [&found](const fs::path& dir) {
        std::error_code ec;
        std::vector<NearbyArchive> here;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code type_ec;
            if (!it->is_regular_file(type_ec)) continue;
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".zip" || ext == ".7z") here.push_back({romset_name(it->path().string()), it->path().string()});
        }
        // Folder listings come in no fixed order: sort each one so the result does not depend on it.
        std::sort(here.begin(), here.end(), [](const NearbyArchive& a, const NearbyArchive& b) { return a.path < b.path; });
        found.insert(found.end(), here.begin(), here.end());
    };
    add_folder(folder);
    std::error_code ec;
    std::vector<fs::path> others;
    for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_directory(type_ec) && it->path() != folder) others.push_back(it->path());
    }
    std::sort(others.begin(), others.end());
    for (const fs::path& dir : others) add_folder(dir);
    // Stable: for equal names the archive's own folder (listed first) stays first.
    std::stable_sort(found.begin(), found.end(),
                     [](const NearbyArchive& a, const NearbyArchive& b) { return a.name < b.name; });
    return found;
}

std::vector<std::string> archives_near(const std::string& archive) {
    std::vector<std::string> names;
    for (const NearbyArchive& a : nearby_archives(archive)) {
        if (names.empty() || names.back() != a.name) names.push_back(a.name);
    }
    return names;
}

}  // namespace poniaident
