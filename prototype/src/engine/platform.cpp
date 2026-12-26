// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/platform.h"

#include "core_rules.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>

namespace poniaident {

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string trim_line(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

bool starts_with(const std::string& text, const char* prefix) {
    return text.rfind(prefix, 0) == 0;
}

// The bucket is decided by the driver file stem. Bootleg boards of a platform (cps1bl_*) run on
// that platform's emulation, so they share its bucket; sibling drivers that only look alike
// (cps2comm, neogeocd, pgm2_memcard) do not.
std::string bucket_for(const std::string& stem) {
    if (stem == "cps1" || starts_with(stem, "cps1bl")) return "cps1";
    if (stem == "cps2") return "cps2";
    if (stem == "cps3") return "cps3";
    if (stem == "neogeo") return "neogeo";
    if (stem == "pgm") return "pgm";
    if (stem == "pgm2") return "pgm2";
    return "arcade";
}

// A driver whose best core order is known from real runs, not from its bucket. Full MAME
// rarely starts the romsets of these boards that the year-versioned MAME core runs.
struct DriverRule {
    const char* stem;  // driver file stem, as in sega/stv.cpp -> stv
    const char* cores[4];
};

const DriverRule kDriverRules[] = {
    {"stv", {"mame2003_plus", "mamearcade", "fbneo", "mame2010"}},
};

// Which cores to try for a bucket, best first. FBNeo leads on the boards it was written for
// (the Capcom, SNK and IGS buckets); every other arcade board starts with the full MAME core,
// which knows the most hardware, and then the lighter cores. Full MAME is always listed here, on
// every target; a front end that does not ship it drops it. Hardware only the current MAME emulates goes to the
// full core alone. These are platform rules, not checks: L2 (a dat match) is what verifies a
// romset for a core. `rule` is set when a driver rule decided the order.
std::vector<std::string> cores_for(const std::string& bucket, const std::string& stem, bool& rule) {
    rule = false;
    if (bucket == "device" || bucket == "unknown") return {};  // nothing to run
    if (bucket == "pgm2") return {"mamearcade"};
    if (bucket == "cps3") return {"fbneo", "mame2010", "mamearcade"};
    if (bucket == "arcade") {
        for (const DriverRule& entry : kDriverRules) {
            if (stem != entry.stem) continue;
            rule = true;
            return {entry.cores[0], entry.cores[1], entry.cores[2], entry.cores[3]};
        }
        return {"mamearcade", "fbneo", "mame2003_plus", "mame2010"};
    }
    return {"fbneo", "mame2003_plus", "mame2010", "mamearcade"};  // cps1, cps2, neogeo, pgm
}

}  // namespace

std::string romset_name(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    name = lower(name);
    for (const char* ext : {".zip", ".7z"}) {
        const std::string suffix = ext;
        if (name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            name.erase(name.size() - suffix.size());
            break;
        }
    }
    return name;
}

Platform platform_from_sourcefile(const std::string& sourcefile) {
    Platform result;
    if (sourcefile.empty()) return result;
    result.known = true;
    result.sourcefile = sourcefile;

    const std::size_t slash = sourcefile.find_last_of('/');
    const std::string folder = slash == std::string::npos ? std::string() : sourcefile.substr(0, slash);
    std::string stem = slash == std::string::npos ? sourcefile : sourcefile.substr(slash + 1);
    const std::size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos && dot > 0) stem.erase(dot);

    result.platform = folder.empty() ? stem : folder + "/" + stem;
    // MAME keeps cpu, sound and other device definitions under devices/: they have roms of their
    // own but are not games, so they get a bucket of their own and no core.
    const bool device = folder == "devices" || starts_with(folder, "devices/");
    result.bucket = device ? "device" : bucket_for(stem);
    result.system = system_from_driver(sourcefile);
    result.cores = cores_for(result.bucket, stem, result.core_rule);
    result.coarse = device || folder == "misc";
    return result;
}

namespace {

constexpr char kMagic[4] = {'P', 'I', 'D', 'X'};
constexpr std::uint32_t kVersion = 2;  // 1: no dependencies in the records; still read
constexpr std::size_t kHeaderBytes = 24;

constexpr std::uint8_t kParent = 1, kBios = 2, kDevice = 3;

const char* kind_name(std::uint8_t kind) {
    switch (kind) {
        case kParent: return "parent";
        case kBios: return "bios";
        case kDevice: return "device";
    }
    return "";
}

std::uint8_t kind_code(const std::string& kind) {
    if (kind == "parent") return kParent;
    if (kind == "bios") return kBios;
    if (kind == "device") return kDevice;
    return 0;
}

// A path or bare name reduced to a lower case romset name in `key` (no allocation). False when
// nothing is left or the name is longer than a record can hold.
bool romset_key(const std::string& name_or_path, char (&key)[256], std::size_t& length) {
    const std::size_t slash = name_or_path.find_last_of("/\\");
    const char* begin = name_or_path.c_str() + (slash == std::string::npos ? 0 : slash + 1);
    length = name_or_path.size() - (slash == std::string::npos ? 0 : slash + 1);
    if (length > 4) {
        const char* tail = begin + length - 4;
        const bool zip = (tail[0] == '.') && (tail[1] | 0x20) == 'z' && (tail[2] | 0x20) == 'i' && (tail[3] | 0x20) == 'p';
        if (zip) length -= 4;
    }
    if (length > 3 && begin[length - 3] == '.' && (begin[length - 2] | 0x20) == '7' && (begin[length - 1] | 0x20) == 'z') {
        length -= 3;
    }
    if (length == 0 || length > 255) return false;
    for (std::size_t i = 0; i < length; ++i) {
        key[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(begin[i])));
    }
    return true;
}

std::uint32_t read_u32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint16_t read_u16(const unsigned char* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

void put_u32(std::string& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out += static_cast<char>((value >> (8 * i)) & 0xFF);
}

void put_u16(std::string& out, std::uint16_t value) {
    out += static_cast<char>(value & 0xFF);
    out += static_cast<char>((value >> 8) & 0xFF);
}

const Platform& unknown_platform() {
    static const Platform value;
    return value;
}

}  // namespace

std::uint16_t PlatformIndex::intern(const std::string& sourcefile) {
    const auto it = driver_ids_.find(sourcefile);
    if (it != driver_ids_.end()) return it->second;
    const std::uint16_t id = static_cast<std::uint16_t>(drivers_.size());
    drivers_.push_back(platform_from_sourcefile(sourcefile));
    driver_ids_.emplace(sourcefile, id);
    return id;
}

bool PlatformIndex::add(const std::string& romset, const std::string& sourcefile) {
    if (binary_ || romset.empty() || sourcefile.empty() || romset.size() > 255) return false;
    if (drivers_.size() >= 65535 && driver_ids_.find(sourcefile) == driver_ids_.end()) return false;
    const std::string key = lower(romset);
    if (id_by_set_.count(key)) return false;
    id_by_set_.emplace(key, intern(sourcefile));
    return true;
}

std::size_t PlatformIndex::load_text(const std::string& text) {
    std::size_t added = 0;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        line = trim_line(line);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        if (add(trim_line(line.substr(0, tab)), trim_line(line.substr(tab + 1)))) ++added;
    }
    return added;
}

bool PlatformIndex::load_tsv(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    // A file load replaces whatever the index held, like load_binary does.
    *this = PlatformIndex();
    std::ostringstream buffer;
    buffer << file.rdbuf();
    load_text(buffer.str());
    if (size() == 0) {
        error = "no entries in " + path;
        return false;
    }
    return true;
}

bool PlatformIndex::load_binary_memory(const void* data, std::size_t size, std::string& error) {
    binary_ = false;
    blob_.clear();
    drivers_.clear();
    driver_ids_.clear();
    id_by_set_.clear();
    extra_deps_.clear();
    set_count_ = 0;
    version_ = 0;
    binary_deps_ = 0;

    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    if (size < kHeaderBytes || std::memcmp(bytes, kMagic, 4) != 0) {
        error = "not a platform index";
        return false;
    }
    const std::uint32_t version = read_u32(bytes + 4);
    if (version != 1 && version != kVersion) {
        error = "unsupported platform index version";
        return false;
    }
    const std::uint32_t driver_count = read_u32(bytes + 8);
    const std::uint32_t set_count = read_u32(bytes + 12);
    const std::uint32_t driver_bytes = read_u32(bytes + 16);
    const std::uint32_t name_bytes = read_u32(bytes + 20);
    const std::uint64_t offsets_bytes = static_cast<std::uint64_t>(set_count) * 4;
    const std::uint64_t expected = kHeaderBytes + static_cast<std::uint64_t>(driver_bytes) + offsets_bytes + name_bytes;
    if (driver_count > 65535 || expected != size) {
        error = "platform index has the wrong size";
        return false;
    }

    // Drivers: a few hundred entries, parsed once into ready answers.
    std::vector<Platform> drivers;
    drivers.reserve(driver_count);
    std::size_t at = kHeaderBytes;
    const std::size_t drivers_end = at + driver_bytes;
    for (std::uint32_t i = 0; i < driver_count; ++i) {
        if (at + 2 > drivers_end) {
            error = "platform index driver table is damaged";
            return false;
        }
        const std::size_t length = read_u16(bytes + at);
        at += 2;
        if (at + length > drivers_end) {
            error = "platform index driver table is damaged";
            return false;
        }
        drivers.push_back(platform_from_sourcefile(std::string(reinterpret_cast<const char*>(bytes + at), length)));
        at += length;
    }

    // Every record must lie inside the name block and name a real driver, so lookups never
    // have to check again; and the names must rise strictly, or the binary search would answer
    // wrong without any sign of it.
    const std::size_t offsets_at = drivers_end;
    const std::size_t names_at = offsets_at + static_cast<std::size_t>(offsets_bytes);
    const unsigned char* previous = nullptr;
    std::size_t previous_length = 0;
    for (std::uint32_t i = 0; i < set_count; ++i) {
        const std::uint32_t offset = read_u32(bytes + offsets_at + static_cast<std::size_t>(i) * 4);
        if (offset >= name_bytes) {
            error = "platform index name table is damaged";
            return false;
        }
        const std::size_t record = names_at + offset;
        const std::size_t length = bytes[record];
        if (offset + 1 + length + 2 > name_bytes || read_u16(bytes + record + 1 + length) >= driver_count) {
            error = "platform index name table is damaged";
            return false;
        }
        if (version >= 2) {
            // Each dependency: a known kind and the index of a record that exists.
            const std::size_t count_at = offset + 1 + length + 2;
            if (count_at + 1 > name_bytes) {
                error = "platform index dependencies are damaged";
                return false;
            }
            const std::size_t count = bytes[names_at + count_at];
            if (count_at + 1 + count * 5 > name_bytes) {
                error = "platform index dependencies are damaged";
                return false;
            }
            for (std::size_t d = 0; d < count; ++d) {
                const unsigned char* dep = bytes + names_at + count_at + 1 + d * 5;
                if (dep[0] < kParent || dep[0] > kDevice || read_u32(dep + 1) >= set_count || read_u32(dep + 1) == i) {
                    error = "platform index dependencies are damaged";
                    return false;
                }
            }
            binary_deps_ += count;
        }
        const unsigned char* name = bytes + record + 1;
        if (previous) {
            const int order = std::memcmp(previous, name, std::min(previous_length, length));
            if (order > 0 || (order == 0 && previous_length >= length)) {
                error = "platform index names are not sorted";
                return false;
            }
        }
        previous = name;
        previous_length = length;
    }

    blob_.assign(bytes, bytes + size);
    drivers_ = std::move(drivers);
    offsets_at_ = offsets_at;
    names_at_ = names_at;
    set_count_ = set_count;
    version_ = version;
    binary_ = true;
    return true;
}

bool PlatformIndex::load_binary(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();
    return load_binary_memory(text.data(), text.size(), error);
}

bool PlatformIndex::load_file(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    char magic[4] = {0, 0, 0, 0};
    file.read(magic, 4);
    file.close();
    if (std::memcmp(magic, kMagic, 4) == 0) return load_binary(path, error);
    return load_tsv(path, error);
}

std::string PlatformIndex::to_binary() const {
    // Collect (romset, driver id) from whichever form holds the data.
    std::vector<std::pair<std::string, std::uint16_t>> sets;
    sets.reserve(size());
    if (binary_) {
        for (std::size_t i = 0; i < set_count_; ++i) {
            const unsigned char* base = blob_.data();
            const std::size_t record = names_at_ + read_u32(base + offsets_at_ + i * 4);
            const std::size_t length = base[record];
            sets.emplace_back(std::string(reinterpret_cast<const char*>(base + record + 1), length),
                              read_u16(base + record + 1 + length));
        }
    } else {
        for (const auto& item : id_by_set_) sets.emplace_back(item.first, item.second);
        std::sort(sets.begin(), sets.end());
    }

    std::string driver_block;
    for (const Platform& driver : drivers_) {
        put_u16(driver_block, static_cast<std::uint16_t>(driver.sourcefile.size()));
        driver_block += driver.sourcefile;
    }
    // Dependencies point at records by index, so the order must be fixed first.
    std::unordered_map<std::string, std::uint32_t> index_of;
    index_of.reserve(sets.size());
    for (std::size_t i = 0; i < sets.size(); ++i) index_of.emplace(sets[i].first, static_cast<std::uint32_t>(i));
    std::string offsets;
    std::string names;
    for (const auto& item : sets) {
        put_u32(offsets, static_cast<std::uint32_t>(names.size()));
        names += static_cast<char>(item.first.size());
        names += item.first;
        put_u16(names, item.second);
        std::string deps;
        std::size_t count = 0;
        for (const Dependency& dep : dependencies(item.first)) {
            const auto target = index_of.find(dep.name);
            if (target == index_of.end() || dep.name == item.first || count == 255) continue;  // nothing to point at
            deps += static_cast<char>(kind_code(dep.kind));
            put_u32(deps, target->second);
            ++count;
        }
        names += static_cast<char>(count);
        names += deps;
    }

    std::string out(kMagic, 4);
    put_u32(out, kVersion);
    put_u32(out, static_cast<std::uint32_t>(drivers_.size()));
    put_u32(out, static_cast<std::uint32_t>(sets.size()));
    put_u32(out, static_cast<std::uint32_t>(driver_block.size()));
    put_u32(out, static_cast<std::uint32_t>(names.size()));
    out += driver_block;
    out += offsets;
    out += names;
    return out;
}

bool PlatformIndex::save_binary(const std::string& path, std::string& error) const {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    const std::string data = to_binary();
    if (!file || !file.write(data.data(), static_cast<std::streamsize>(data.size()))) {
        error = "cannot write " + path;
        return false;
    }
    return true;
}

bool PlatformIndex::find_id(const char* name, std::size_t length, std::uint16_t& id) const {
    if (!binary_) {
        const auto it = id_by_set_.find(std::string(name, length));
        if (it == id_by_set_.end()) return false;
        id = it->second;
        return true;
    }
    std::size_t record = 0;
    if (!find_record(name, length, record)) return false;
    id = read_u16(blob_.data() + record + 1 + blob_[record]);
    return true;
}

const Platform& PlatformIndex::classify(const std::string& name_or_path) const {
    // Reduce the argument to a lower case romset name in a stack buffer: no allocation per lookup.
    char key[256];
    std::size_t length = 0;
    if (!romset_key(name_or_path, key, length)) return unknown_platform();
    std::uint16_t id = 0;
    if (!find_id(key, length, id) || id >= drivers_.size()) return unknown_platform();
    return drivers_[id];
}

bool PlatformIndex::find_record(const char* name, std::size_t length, std::size_t& record) const {
    const unsigned char* base = blob_.data();
    std::size_t low = 0;
    std::size_t high = set_count_;
    while (low < high) {
        const std::size_t mid = low + (high - low) / 2;
        const std::size_t at = names_at_ + read_u32(base + offsets_at_ + mid * 4);
        const std::size_t other = base[at];
        int result = std::memcmp(base + at + 1, name, std::min(other, length));
        if (result == 0) result = other < length ? -1 : (other > length ? 1 : 0);
        if (result == 0) {
            record = at;
            return true;
        }
        if (result < 0) low = mid + 1;
        else high = mid;
    }
    return false;
}

std::string PlatformIndex::record_name(std::size_t index) const {
    const unsigned char* base = blob_.data();
    const std::size_t at = names_at_ + read_u32(base + offsets_at_ + index * 4);
    return std::string(reinterpret_cast<const char*>(base + at + 1), base[at]);
}

std::vector<Dependency> PlatformIndex::dependencies(const std::string& name_or_path) const {
    std::vector<Dependency> out;
    char key[256];
    std::size_t length = 0;
    if (!romset_key(name_or_path, key, length)) return out;

    if (binary_ && version_ >= 2) {
        std::size_t record = 0;
        if (find_record(key, length, record)) {
            const unsigned char* base = blob_.data();
            std::size_t at = record + 1 + base[record] + 2;
            const std::size_t count = base[at++];
            for (std::size_t i = 0; i < count; ++i, at += 5) {
                out.push_back({record_name(read_u32(base + at + 1)), kind_name(base[at])});
            }
        }
    }
    const auto it = extra_deps_.find(std::string(key, length));
    if (it != extra_deps_.end()) {
        for (const auto& dep : it->second) {
            const bool known = std::any_of(out.begin(), out.end(), [&dep](const Dependency& d) { return d.name == dep.second; });
            if (!known) out.push_back({dep.second, kind_name(dep.first)});
        }
        // Keep the documented order across both sources: parents, then bioses, then devices.
        std::stable_sort(out.begin(), out.end(), [](const Dependency& a, const Dependency& b) {
            return kind_code(a.kind) < kind_code(b.kind);
        });
    }
    return out;
}

std::size_t PlatformIndex::load_dependencies_text(const std::string& text) {
    std::size_t added = 0;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        line = trim_line(line);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t first = line.find('\t');
        const std::size_t second = first == std::string::npos ? first : line.find('\t', first + 1);
        if (second == std::string::npos) continue;
        const std::string romset = lower(trim_line(line.substr(0, first)));
        const std::string dep = lower(trim_line(line.substr(first + 1, second - first - 1)));
        const std::uint8_t kind = kind_code(trim_line(line.substr(second + 1)));
        if (romset.empty() || dep.empty() || romset.size() > 255 || dep.size() > 255 || kind == 0 || dep == romset) continue;
        // Already stored in the binary index, or already loaded: not twice.
        bool known = false;
        for (const Dependency& existing : dependencies(romset)) known = known || existing.name == dep;
        if (known) continue;
        extra_deps_[romset].push_back({kind, dep});
        ++added;
    }
    return added;
}

bool PlatformIndex::load_dependencies_tsv(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    load_dependencies_text(buffer.str());
    if (dependency_count() == 0) {
        error = "no dependencies in " + path;
        return false;
    }
    return true;
}

std::size_t PlatformIndex::dependency_count() const {
    std::size_t count = binary_deps_;
    for (const auto& item : extra_deps_) count += item.second.size();
    return count;
}

}  // namespace poniaident
