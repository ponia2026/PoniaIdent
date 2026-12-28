// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "dat_reader.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace poniaident {
namespace {

bool unescape(std::string& value) {
    if (value.find('&') == std::string::npos) return true;
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '&') {
            out.push_back(value[i]);
            continue;
        }
        const std::size_t semi = value.find(';', i);
        if (semi == std::string::npos || semi - i > 8) {
            out.push_back(value[i]);
            continue;
        }
        const std::string entity = value.substr(i + 1, semi - i - 1);
        if (entity == "amp") out.push_back('&');
        else if (entity == "lt") out.push_back('<');
        else if (entity == "gt") out.push_back('>');
        else if (entity == "quot") out.push_back('"');
        else if (entity == "apos") out.push_back('\'');
        else out.append(value, i, semi - i + 1);
        i = semi;
    }
    value.swap(out);
    return true;
}

// Finds key="value" inside one tag text. The key has to start at a word boundary so that
// "name" does not match inside "romname".
bool find_attr(const std::string& tag, const char* key, std::string& value) {
    const std::size_t key_length = std::strlen(key);
    std::size_t pos = 0;
    while ((pos = tag.find(key, pos)) != std::string::npos) {
        const bool at_word_start = pos == 0 || std::isspace(static_cast<unsigned char>(tag[pos - 1]));
        if (at_word_start) {
            std::size_t p = pos + key_length;
            while (p < tag.size() && std::isspace(static_cast<unsigned char>(tag[p]))) ++p;
            if (p < tag.size() && tag[p] == '=') {
                ++p;
                while (p < tag.size() && std::isspace(static_cast<unsigned char>(tag[p]))) ++p;
                if (p < tag.size() && (tag[p] == '"' || tag[p] == '\'')) {
                    const char quote = tag[p++];
                    const std::size_t end = tag.find(quote, p);
                    if (end == std::string::npos) return false;
                    value.assign(tag, p, end - p);
                    unescape(value);
                    return true;
                }
            }
        }
        pos += key_length;
    }
    return false;
}

std::string tag_name(const std::string& tag) {
    std::size_t p = 1;
    if (p < tag.size() && tag[p] == '/') ++p;
    const std::size_t start = p;
    while (p < tag.size()) {
        const unsigned char c = static_cast<unsigned char>(tag[p]);
        if (std::isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.') ++p;
        else break;
    }
    return tag.substr(start, p - start);
}

bool parse_decimal(const std::string& text, std::uint64_t& value) {
    if (text.empty() || text.size() > 20) return false;
    std::uint64_t result = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (result > (UINT64_MAX - digit) / 10) return false;
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

bool parse_crc(const std::string& text, std::uint32_t& value) {
    if (text.empty() || text.size() > 8) return false;
    std::uint32_t result = 0;
    for (const char c : text) {
        int digit = 0;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return false;
        result = (result << 4) | static_cast<std::uint32_t>(digit);
    }
    value = result;
    return true;
}

}  // namespace

bool read_dat(const std::string& path, std::vector<SetDef>& out, std::string& err) {
    std::string text;
    {
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::fopen(path.c_str(), "rb"), std::fclose);
        if (!file) {
            err = "cannot open dat file";
            return false;
        }
        char buffer[65536];
        std::size_t read = 0;
        while ((read = std::fread(buffer, 1, sizeof buffer, file.get())) > 0) {
            text.append(buffer, read);
            if (text.size() > 512ull * 1024 * 1024) {
                err = "dat file is implausibly large";
                return false;
            }
        }
    }
    if (text.empty()) {
        err = "dat file is empty";
        return false;
    }

    out.clear();
    SetDef current;
    bool have_set = false;
    bool in_software_list = false;

    std::size_t i = 0;
    while ((i = text.find('<', i)) != std::string::npos) {
        if (text.compare(i, 4, "<!--") == 0) {
            const std::size_t end = text.find("-->", i + 4);
            if (end == std::string::npos) break;
            i = end + 3;
            continue;
        }
        if (text.compare(i, 2, "<?") == 0 || text.compare(i, 2, "<!") == 0) {
            const std::size_t end = text.find('>', i);
            if (end == std::string::npos) break;
            i = end + 1;
            continue;
        }

        const std::size_t close = text.find('>', i);
        if (close == std::string::npos) break;

        const std::string tag = text.substr(i, close - i + 1);
        const bool closing = tag.size() > 1 && tag[1] == '/';
        const std::string name = tag_name(tag);

        if (name == "softwarelist") {
            // Older dats wrap a whole <softwarelist>...</softwarelist> block. MAME's own listxml
            // instead puts a self closing <softwarelist name="..."/> inside a machine, which has
            // no end tag and must not switch the reader into "skip everything" mode.
            const bool self_closing = tag.size() >= 2 && tag[tag.size() - 2] == '/';
            if (!self_closing) in_software_list = !closing;
        } else if (!in_software_list && (name == "game" || name == "machine")) {
            if (closing) {
                if (have_set) {
                    out.push_back(current);
                    current = SetDef();
                    have_set = false;
                }
            } else {
                if (have_set) {
                    out.push_back(current);
                    current = SetDef();
                }
                std::string value;
                if (find_attr(tag, "name", value)) current.name = value;
                if (find_attr(tag, "cloneof", value)) current.parent = value;
                if (find_attr(tag, "romof", value)) current.romof = value;
                if (find_attr(tag, "sourcefile", value)) current.sourcefile = value;
                if (find_attr(tag, "isbios", value) && value == "yes") current.is_bios = true;
                // A device (a sound chip, a cpu board) is not a game either; it is only ever
                // borrowed by other machines, so it is treated like a bios.
                if (find_attr(tag, "isdevice", value) && value == "yes") current.is_bios = true;
                have_set = !current.name.empty();
            }
        } else if (!in_software_list && have_set && name == "rom" && !closing) {
            RomDef rom;
            std::string value;
            if (!find_attr(tag, "name", value)) {
                i = close + 1;
                continue;
            }
            rom.name = value;
            if (find_attr(tag, "size", value)) parse_decimal(value, rom.size);
            if (find_attr(tag, "crc", value)) rom.has_crc = parse_crc(value, rom.crc);
            if (find_attr(tag, "merge", value) && !value.empty()) rom.merge = true;
            bool nodump = false;
            if (find_attr(tag, "status", value)) {
                if (value == "nodump") {
                    nodump = true;
                    ++current.nodump;
                } else if (value == "baddump") {
                    ++current.baddump;
                }
            }
            if (!nodump && rom.has_crc && rom.size > 0) current.roms.push_back(std::move(rom));
        } else if (!in_software_list && have_set && name == "description" && !closing) {
            // <description>Title</description>: the only element whose text matters here.
            const std::size_t end = text.find("</description>", close + 1);
            if (end != std::string::npos && end - close < 512 && current.title.empty()) {
                std::string value = text.substr(close + 1, end - close - 1);
                unescape(value);
                current.title = value;
            }
        } else if (!in_software_list && have_set && name == "driver" && !closing) {
            std::string value;
            if (find_attr(tag, "status", value)) current.driver_status = value;
        }

        i = close + 1;
    }

    if (have_set) out.push_back(current);

    if (out.empty()) {
        err = "no <game> or <machine> elements found: not a MAME or FBNeo style xml dat";
        return false;
    }
    return true;
}

}  // namespace poniaident
