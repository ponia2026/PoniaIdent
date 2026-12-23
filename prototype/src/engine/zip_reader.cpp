// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "zip_reader.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#if defined(_WIN32)
#  define PONIA_FSEEK _fseeki64
#  define PONIA_FTELL _ftelli64
#else
#  define PONIA_FSEEK fseeko
#  define PONIA_FTELL ftello
#endif

namespace poniaident {
namespace {

constexpr std::uint32_t kSigEocd = 0x06054b50u;
constexpr std::uint32_t kSigEocd64 = 0x06064b50u;
constexpr std::uint32_t kSigEocd64Locator = 0x07064b50u;
constexpr std::uint32_t kSigCentral = 0x02014b50u;

std::uint16_t rd16(const unsigned char* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t rd32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t rd64(const unsigned char* p) {
    return static_cast<std::uint64_t>(rd32(p)) | (static_cast<std::uint64_t>(rd32(p + 4)) << 32);
}

bool read_at(std::FILE* f, std::uint64_t offset, unsigned char* buffer, std::size_t length) {
    if (PONIA_FSEEK(f, static_cast<long long>(offset), SEEK_SET) != 0) return false;
    return std::fread(buffer, 1, length, f) == length;
}

struct FileCloser {
    void operator()(std::FILE* f) const {
        if (f) std::fclose(f);
    }
};

bool file_size(std::FILE* f, std::uint64_t& size) {
    if (PONIA_FSEEK(f, 0, SEEK_END) != 0) return false;
    const auto end = PONIA_FTELL(f);
    if (end < 0) return false;
    size = static_cast<std::uint64_t>(end);
    return true;
}

}  // namespace

bool read_zip(const std::string& path, ZipArchive& out, std::string& err) {
    out = ZipArchive();
    out.path = path;

    std::unique_ptr<std::FILE, FileCloser> file(std::fopen(path.c_str(), "rb"));
    if (!file) {
        err = "cannot open archive";
        return false;
    }

    std::uint64_t size = 0;
    if (!file_size(file.get(), size)) {
        err = "cannot determine archive size";
        return false;
    }
    out.file_size = size;
    if (size < 22) {
        err = "file is too small to be a zip archive";
        return false;
    }

    // The end of central directory record is at most 22 bytes plus a 64 KiB comment.
    const std::size_t tail_length = static_cast<std::size_t>(size < 66560 ? size : 66560);
    std::vector<unsigned char> tail(tail_length);
    if (!read_at(file.get(), size - tail_length, tail.data(), tail_length)) {
        err = "cannot read archive tail";
        return false;
    }

    std::ptrdiff_t eocd = -1;
    for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(tail_length) - 22; i >= 0; --i) {
        if (rd32(&tail[static_cast<std::size_t>(i)]) == kSigEocd) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        err = "not a zip archive: no end of central directory record";
        return false;
    }

    const unsigned char* eocd_ptr = &tail[static_cast<std::size_t>(eocd)];
    std::uint64_t entries = rd16(eocd_ptr + 10);
    std::uint64_t cd_size = rd32(eocd_ptr + 12);
    std::uint64_t cd_offset = rd32(eocd_ptr + 16);

    const bool needs_zip64 = cd_offset == 0xFFFFFFFFu || cd_size == 0xFFFFFFFFu || entries == 0xFFFFu;
    if (needs_zip64 && eocd >= 20) {
        const unsigned char* locator = eocd_ptr - 20;
        if (rd32(locator) == kSigEocd64Locator) {
            const std::uint64_t record_offset = rd64(locator + 8);
            unsigned char record[56];
            if (read_at(file.get(), record_offset, record, sizeof record) && rd32(record) == kSigEocd64) {
                entries = rd64(record + 32);
                cd_size = rd64(record + 40);
                cd_offset = rd64(record + 48);
            }
        }
    }

    if (cd_size == 0) {
        out.entries.clear();
        return true;
    }
    if (cd_size > 512ull * 1024 * 1024) {
        err = "central directory is implausibly large";
        return false;
    }
    if (cd_offset > size || cd_size > size - cd_offset) {
        err = "central directory lies outside the file";
        return false;
    }

    std::vector<unsigned char> directory(static_cast<std::size_t>(cd_size));
    if (!read_at(file.get(), cd_offset, directory.data(), directory.size())) {
        err = "cannot read central directory";
        return false;
    }

    std::size_t p = 0;
    for (std::uint64_t i = 0; i < entries; ++i) {
        if (p + 46 > directory.size()) {
            err = "central directory is truncated";
            return false;
        }
        if (rd32(&directory[p]) != kSigCentral) {
            err = "bad central directory entry";
            return false;
        }

        const unsigned char* head = &directory[p];
        const std::uint16_t flags = rd16(head + 8);
        const std::uint32_t crc = rd32(head + 16);
        std::uint64_t compressed = rd32(head + 20);
        std::uint64_t uncompressed = rd32(head + 24);
        const std::uint16_t name_length = rd16(head + 28);
        const std::uint16_t extra_length = rd16(head + 30);
        const std::uint16_t comment_length = rd16(head + 32);

        const std::size_t entry_length =
            46u + static_cast<std::size_t>(name_length) + extra_length + comment_length;
        if (p + entry_length > directory.size()) {
            err = "central directory entry is truncated";
            return false;
        }

        ZipEntry entry;
        entry.name.assign(reinterpret_cast<const char*>(head + 46), name_length);
        entry.crc = crc;
        entry.encrypted = (flags & 0x0001u) != 0;

        if (uncompressed == 0xFFFFFFFFu || compressed == 0xFFFFFFFFu) {
            const unsigned char* extra = head + 46 + name_length;
            std::size_t left = extra_length;
            while (left >= 4) {
                const std::uint16_t id = rd16(extra);
                const std::uint16_t field_size = rd16(extra + 2);
                if (static_cast<std::size_t>(field_size) + 4u > left) break;
                if (id == 0x0001u) {
                    const unsigned char* q = extra + 4;
                    std::size_t q_left = field_size;
                    if (uncompressed == 0xFFFFFFFFu && q_left >= 8) {
                        uncompressed = rd64(q);
                        q += 8;
                        q_left -= 8;
                    }
                    if (compressed == 0xFFFFFFFFu && q_left >= 8) {
                        compressed = rd64(q);
                    }
                    break;
                }
                extra += 4u + field_size;
                left -= 4u + field_size;
            }
        }
        entry.size = uncompressed;

        const bool is_directory = !entry.name.empty() && entry.name.back() == '/';
        if (!is_directory) out.entries.push_back(std::move(entry));

        p += entry_length;
    }

    return true;
}

}  // namespace poniaident
