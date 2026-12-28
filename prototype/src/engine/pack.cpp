// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/pack.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>

#include "core_rules.h"
#include "dat_reader.h"

namespace poniaident {
namespace {

constexpr char kMagic[4] = {'P', 'I', 'D', 'B'};
// Version 2 adds a flags byte to every rom (bit 0: merge). Version 1 packs are still read.
constexpr std::uint32_t kFormatVersion = 2;
constexpr std::uint32_t kOldestVersion = 1;

// Fixed sizes of the records, used to reject a count that cannot possibly fit the file.
constexpr std::size_t kSetRecordBytes = 6 * 4 + 1 + 3 * 4;
constexpr std::size_t kRomRecordBytes = 4 + 4 + 8;  // version 1; version 2 adds one byte

class Writer {
public:
    void u8(std::uint8_t value) { bytes_.push_back(value); }
    void u32(std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) bytes_.push_back(static_cast<std::uint8_t>(value >> shift));
    }
    void u64(std::uint64_t value) {
        for (int shift = 0; shift < 64; shift += 8) bytes_.push_back(static_cast<std::uint8_t>(value >> shift));
    }
    void raw(const void* data, std::size_t size) {
        const std::uint8_t* p = static_cast<const std::uint8_t*>(data);
        bytes_.insert(bytes_.end(), p, p + size);
    }
    const std::vector<std::uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<std::uint8_t> bytes_;
};

// Every distinct string is stored once; index 0 is always the empty string.
class StringPool {
public:
    StringPool() { add(""); }
    std::uint32_t add(const std::string& text) {
        const auto it = index_.find(text);
        if (it != index_.end()) return it->second;
        const std::uint32_t id = static_cast<std::uint32_t>(items_.size());
        items_.push_back(text);
        index_.emplace(text, id);
        return id;
    }
    const std::vector<std::string>& items() const { return items_; }

private:
    std::vector<std::string> items_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

class Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}
    bool ok() const { return ok_; }
    std::size_t remaining() const { return size_ - pos_; }

    std::uint8_t u8() {
        if (!need(1)) return 0;
        return data_[pos_++];
    }
    std::uint32_t u32() {
        if (!need(4)) return 0;
        std::uint32_t value = 0;
        for (int shift = 0; shift < 32; shift += 8) value |= static_cast<std::uint32_t>(data_[pos_++]) << shift;
        return value;
    }
    std::uint64_t u64() {
        if (!need(8)) return 0;
        std::uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 8) value |= static_cast<std::uint64_t>(data_[pos_++]) << shift;
        return value;
    }
    bool bytes(std::string& out, std::size_t length) {
        if (!need(length)) return false;
        out.assign(reinterpret_cast<const char*>(data_ + pos_), length);
        pos_ += length;
        return true;
    }

private:
    bool need(std::size_t count) {
        if (!ok_ || count > size_ - pos_) {
            ok_ = false;
            return false;
        }
        return true;
    }

    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

std::string base_name(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

bool write_pack(const std::string& path, const std::vector<PackSource>& sources, std::string& err) {
    StringPool pool;
    Writer body;

    for (const PackSource& source : sources) {
        body.u32(pool.add(source.core));
        body.u32(pool.add(source.label));
        body.u32(static_cast<std::uint32_t>(source.sets.size()));
        for (const SetDef& set : source.sets) {
            body.u32(pool.add(set.name));
            body.u32(pool.add(set.parent));
            body.u32(pool.add(set.romof));
            body.u32(pool.add(set.sourcefile));
            body.u32(pool.add(set.title));
            body.u32(pool.add(set.driver_status));
            body.u8(set.is_bios ? 1 : 0);
            body.u32(static_cast<std::uint32_t>(set.baddump));
            body.u32(static_cast<std::uint32_t>(set.nodump));
            body.u32(static_cast<std::uint32_t>(set.roms.size()));
            for (const RomDef& rom : set.roms) {
                body.u32(pool.add(rom.name));
                body.u32(rom.crc);
                body.u64(rom.size);
                body.u8(rom.merge ? 1 : 0);
            }
        }
    }

    Writer out;
    out.raw(kMagic, sizeof kMagic);
    out.u32(kFormatVersion);
    out.u32(static_cast<std::uint32_t>(sources.size()));
    out.u32(static_cast<std::uint32_t>(pool.items().size()));
    for (const std::string& item : pool.items()) {
        out.u32(static_cast<std::uint32_t>(item.size()));
        out.raw(item.data(), item.size());
    }
    out.raw(body.bytes().data(), body.bytes().size());

    std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::fopen(path.c_str(), "wb"), std::fclose);
    if (!file) {
        err = "cannot create " + path;
        return false;
    }
    if (std::fwrite(out.bytes().data(), 1, out.bytes().size(), file.get()) != out.bytes().size()) {
        err = "short write to " + path;
        return false;
    }
    return true;
}

bool read_pack(const std::string& path, std::vector<PackSource>& out, std::string& err) {
    std::vector<std::uint8_t> data;
    {
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::fopen(path.c_str(), "rb"), std::fclose);
        if (!file) {
            err = "cannot open pack " + path;
            return false;
        }
        std::uint8_t buffer[65536];
        std::size_t got = 0;
        while ((got = std::fread(buffer, 1, sizeof buffer, file.get())) > 0) {
            data.insert(data.end(), buffer, buffer + got);
            if (data.size() > 1024ull * 1024 * 1024) {
                err = "pack is implausibly large";
                return false;
            }
        }
    }
    if (!read_pack_memory(data.data(), data.size(), out, err)) {
        if (err.rfind("not an answer pack", 0) == 0) err += ": " + path;
        return false;
    }
    return true;
}

bool read_pack_memory(const void* buffer, std::size_t length, std::vector<PackSource>& out,
                      std::string& err) {
    const std::uint8_t* data = static_cast<const std::uint8_t*>(buffer);
    if (!data || length < 16 || std::memcmp(data, kMagic, sizeof kMagic) != 0) {
        err = "not an answer pack";
        return false;
    }

    Reader in(data + sizeof kMagic, length - sizeof kMagic);
    const std::uint32_t version = in.u32();
    if (version < kOldestVersion || version > kFormatVersion) {
        err = "answer pack format " + std::to_string(version) + " is not supported by this build";
        return false;
    }
    const std::uint32_t source_count = in.u32();
    const std::uint32_t pool_count = in.u32();
    if (!in.ok() || pool_count > in.remaining() / 4 || source_count > in.remaining()) {
        err = "damaged answer pack (header)";
        return false;
    }

    std::vector<std::string> pool(pool_count);
    for (std::uint32_t i = 0; i < pool_count; ++i) {
        const std::uint32_t length = in.u32();
        if (!in.ok() || !in.bytes(pool[i], length)) {
            err = "damaged answer pack (strings)";
            return false;
        }
    }
    auto text = [&pool](std::uint32_t id) -> const std::string& {
        static const std::string empty;
        return id < pool.size() ? pool[id] : empty;
    };

    out.clear();
    out.reserve(source_count);
    for (std::uint32_t s = 0; s < source_count; ++s) {
        PackSource source;
        source.core = text(in.u32());
        source.label = text(in.u32());
        const std::uint32_t set_count = in.u32();
        if (!in.ok() || set_count > in.remaining() / kSetRecordBytes) {
            err = "damaged answer pack (sets)";
            return false;
        }
        source.sets.resize(set_count);
        for (std::uint32_t i = 0; i < set_count; ++i) {
            SetDef& set = source.sets[i];
            set.name = text(in.u32());
            set.parent = text(in.u32());
            set.romof = text(in.u32());
            set.sourcefile = text(in.u32());
            set.title = text(in.u32());
            set.driver_status = text(in.u32());
            set.is_bios = in.u8() != 0;
            set.baddump = in.u32();
            set.nodump = in.u32();
            const std::uint32_t rom_count = in.u32();
            const std::size_t rom_bytes = kRomRecordBytes + (version >= 2 ? 1 : 0);
            if (!in.ok() || rom_count > in.remaining() / rom_bytes) {
                err = "damaged answer pack (roms)";
                return false;
            }
            set.roms.resize(rom_count);
            for (std::uint32_t r = 0; r < rom_count; ++r) {
                RomDef& rom = set.roms[r];
                rom.name = text(in.u32());
                rom.crc = in.u32();
                rom.size = in.u64();
                rom.has_crc = true;
                if (version >= 2) rom.merge = (in.u8() & 1) != 0;
            }
        }
        if (!in.ok()) {
            err = "damaged answer pack (truncated)";
            return false;
        }
        out.push_back(std::move(source));
    }
    return true;
}

bool build_pack(const std::vector<std::string>& dat_paths, const std::string& out_path,
                std::size_t& sets_written, std::string& err) {
    std::vector<PackSource> sources;
    sets_written = 0;
    for (const std::string& dat_path : dat_paths) {
        PackSource source;
        if (!read_dat(dat_path, source.sets, err)) {
            err = dat_path + ": " + err;
            return false;
        }
        source.core = core_from_dat_path(dat_path);
        source.label = base_name(dat_path);
        sets_written += source.sets.size();
        sources.push_back(std::move(source));
    }
    return write_pack(out_path, sources, err);
}

}  // namespace poniaident
