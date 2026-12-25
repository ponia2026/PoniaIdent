// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/l3.h"

#include "poniaident/messages.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace poniaident {

namespace {

// FIPS 180-4 SHA-256. Small and dependency free: the engine hashes a few hundred bytes per set.
constexpr std::uint32_t kRound[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void compress(std::uint32_t state[8], const unsigned char block[64]) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) | (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) | static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t t1 = h + s1 + ch + kRound[i] + w[i];
        const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t begin = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', begin);
        if (tab == std::string::npos) {
            parts.push_back(line.substr(begin));
            return parts;
        }
        parts.push_back(line.substr(begin, tab - begin));
        begin = tab + 1;
    }
}

std::string key_of(const std::string& romset, const std::string& algo, const std::string& hash,
                   const std::string& core) {
    return romset + '\t' + algo + '\t' + hash + '\t' + core;
}

}  // namespace

std::string sha256_hex(const std::string& data) {
    std::uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                              0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const std::uint64_t bit_length = static_cast<std::uint64_t>(data.size()) * 8;

    std::string padded = data;
    padded += static_cast<char>(0x80);
    while (padded.size() % 64 != 56) padded += '\0';
    for (int i = 7; i >= 0; --i) padded += static_cast<char>((bit_length >> (8 * i)) & 0xFF);

    for (std::size_t at = 0; at < padded.size(); at += 64) {
        compress(state, reinterpret_cast<const unsigned char*>(padded.data() + at));
    }
    char out[65];
    for (int i = 0; i < 8; ++i) std::snprintf(out + i * 8, 9, "%08x", state[i]);
    return std::string(out, 64);
}

std::string crc_list_hash(std::vector<std::uint32_t> crcs) {
    std::sort(crcs.begin(), crcs.end());
    std::string text;
    text.reserve(crcs.size() * 8);
    char hex[9];
    for (const std::uint32_t crc : crcs) {
        std::snprintf(hex, sizeof hex, "%08x", crc);
        text.append(hex, 8);
    }
    return sha256_hex(text).substr(0, 16);
}

bool counts_in_archive_hash(const std::string& entry_name, std::uint64_t size) {
    if (size == 0 || entry_name.empty() || entry_name.back() == '/') return false;
    const std::size_t slash = entry_name.find_last_of("/\\");
    const std::size_t dot = entry_name.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return true;
    std::string ext = entry_name.substr(dot);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* side : {".txt", ".nfo", ".md", ".dat", ".xml", ".json", ".ini", ".cfg"}) {
        if (ext == side) return false;
    }
    return true;
}

std::string l3_verdict_for(double ok_ratio) {
    if (ok_ratio >= 0.90) return "high";
    if (ok_ratio >= 0.50) return "medium";
    return "fails";
}

namespace {

// One parsed line of a published table, by column name.
using Fields = std::vector<std::string>;

// Reads a published table: '#' lines are skipped, and the first other line must be a header that
// holds every name in `required` (and none of `forbidden`, so the two published files can never
// be loaded the wrong way round). Whether a line is trusted comes from its `trusted` column, or,
// in the older layout, from a non-empty `core_hash`. Calls `row` for every data line with the
// required values in `required` order.
// Returns the number of lines `row` accepted; 0 when the header is missing or incomplete.
template <typename Row>
std::size_t read_table(const std::string& text, const std::vector<std::string>& required,
                       const std::vector<std::string>& forbidden, Row row) {
    std::istringstream stream(text);
    std::string line;
    std::vector<std::size_t> at;
    std::size_t trusted_at = std::string::npos;  // "trusted" column
    std::size_t core_hash_at = std::string::npos;  // older layout: an empty core_hash is untrusted
    bool header_seen = false;
    std::size_t read = 0;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const Fields f = split_tabs(line);
        if (!header_seen) {
            header_seen = true;
            for (const std::string& name : forbidden) {
                if (std::find(f.begin(), f.end(), name) != f.end()) return 0;
            }
            for (const std::string& name : required) {
                const auto it = std::find(f.begin(), f.end(), name);
                if (it == f.end()) return 0;  // without a needed column nothing can be trusted
                at.push_back(static_cast<std::size_t>(it - f.begin()));
            }
            const auto trusted = std::find(f.begin(), f.end(), "trusted");
            if (trusted != f.end()) trusted_at = static_cast<std::size_t>(trusted - f.begin());
            const auto core_hash = std::find(f.begin(), f.end(), "core_hash");
            if (core_hash != f.end()) core_hash_at = static_cast<std::size_t>(core_hash - f.begin());
            if (trusted_at == std::string::npos && core_hash_at == std::string::npos) return 0;
            continue;
        }
        std::size_t needed = 0;
        for (const std::size_t position : at) needed = std::max(needed, position + 1);
        const std::size_t trust_column = trusted_at != std::string::npos ? trusted_at : core_hash_at;
        needed = std::max(needed, trust_column + 1);
        if (f.size() < needed) continue;
        Fields values;
        values.reserve(at.size());
        for (const std::size_t position : at) values.push_back(f[position]);
        const bool trusted = trusted_at != std::string::npos ? f[trusted_at] == "1" : !f[core_hash_at].empty();
        if (row(values, trusted)) ++read;
    }
    return read;
}

// users, installs and ok_ratio as text; false when any of them is not a usable number.
bool parse_counts(const std::string& users_text, const std::string& installs_text, const std::string& ratio_text,
                  unsigned& users, unsigned& installs, double& ok_ratio) {
    char* end = nullptr;
    const unsigned long u = std::strtoul(users_text.c_str(), &end, 10);
    if (end == users_text.c_str() || u == 0) return false;
    const unsigned long i = std::strtoul(installs_text.c_str(), &end, 10);
    if (end == installs_text.c_str() || i == 0) return false;
    const double r = std::strtod(ratio_text.c_str(), &end);
    if (end == ratio_text.c_str() || r < 0.0 || r > 1.0) return false;
    users = static_cast<unsigned>(u);
    installs = static_cast<unsigned>(i);
    ok_ratio = r;
    return true;
}

std::string read_whole(const std::string& path, bool& ok) {
    std::ifstream file(path, std::ios::binary);
    ok = static_cast<bool>(file);
    std::ostringstream buffer;
    if (ok) buffer << file.rdbuf();
    return buffer.str();
}

}  // namespace

void L3Results::add_line(Sum& sum, unsigned users, unsigned installs, double ok_ratio, bool trusted) {
    sum.ok_weight += ok_ratio * static_cast<double>(users);
    sum.weight += users;
    sum.users = std::max(sum.users, users);
    sum.installs = std::max(sum.installs, installs);
    if (trusted) sum.trusted = true;
}

void L3Results::fill(const Sum& sum, const char* scope, L3Verdict& out) {
    out.users = sum.users;
    out.installs = sum.installs;
    out.ok_ratio = sum.ok_weight / static_cast<double>(sum.weight);
    out.verdict = l3_verdict_for(out.ok_ratio);
    out.scope = scope;
    // Only sources that could not read their core binary back this answer: never "high".
    if (!sum.trusted && out.verdict == "high") out.verdict = "medium";
}

std::size_t L3Results::load_text(const std::string& text) {
    // romset crc_set_hash hash_algo core users installs ok_ratio
    const std::size_t read = read_table(
        text, {"romset", "crc_set_hash", "hash_algo", "core", "users", "installs", "ok_ratio"}, {"contents"},
        [this](const Fields& f, bool trusted) {
            if (f[0].empty() || f[1].empty() || f[2].empty() || f[3].empty()) return false;
            unsigned users = 0, installs = 0;
            double ok_ratio = 0.0;
            if (!parse_counts(f[4], f[5], f[6], users, installs, ok_ratio)) return false;
            add_line(sums_[key_of(f[0], f[2], f[1], f[3])], users, installs, ok_ratio, trusted);
            return true;
        });
    rows_ += read;
    return read;
}

std::size_t L3Results::load_rollup_text(const std::string& text) {
    // romset core users installs ok_ratio contents; a file with crc_set_hash is the exact one.
    const std::size_t read = read_table(
        text, {"romset", "core", "users", "installs", "ok_ratio", "contents"}, {"crc_set_hash"},
        [this](const Fields& f, bool trusted) {
            if (f[0].empty() || f[1].empty()) return false;
            unsigned users = 0, installs = 0;
            double ok_ratio = 0.0;
            if (!parse_counts(f[2], f[3], f[4], users, installs, ok_ratio)) return false;
            add_line(rollup_[f[0] + '\t' + f[1]], users, installs, ok_ratio, trusted);
            return true;
        });
    rollup_rows_ += read;
    return read;
}

bool L3Results::load_tsv(const std::string& path, std::string& error) {
    bool ok = false;
    const std::string text = read_whole(path, ok);
    if (!ok) {
        error = "cannot open " + path;
        return false;
    }
    if (load_text(text) == 0) {
        error = "no results in " + path + " (or not an exact results file)";
        return false;
    }
    return true;
}

bool L3Results::load_rollup_tsv(const std::string& path, std::string& error) {
    bool ok = false;
    const std::string text = read_whole(path, ok);
    if (!ok) {
        error = "cannot open " + path;
        return false;
    }
    if (load_rollup_text(text) == 0) {
        error = "no results in " + path + " (or not a rollup file)";
        return false;
    }
    return true;
}

bool L3Results::find(const std::string& romset, const std::string& hash_algo, const std::string& hash,
                     const std::string& core, L3Verdict& out) const {
    const auto it = sums_.find(key_of(romset, hash_algo, hash, core));
    if (it == sums_.end() || it->second.weight == 0) return false;
    fill(it->second, "exact", out);
    return true;
}

bool L3Results::find_rollup(const std::string& romset, const std::string& core, L3Verdict& out) const {
    const auto it = rollup_.find(romset + '\t' + core);
    if (it == rollup_.end() || it->second.weight == 0) return false;
    fill(it->second, "rollup", out);
    // Any version of the set, not this content: it can show there is something to look at, never vouch.
    if (out.verdict == "high") out.verdict = "medium";
    return true;
}

namespace {

// A real set name as the report format allows it: lowercase letters, digits and underscores.
bool reportable_set_name(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    for (const char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

}  // namespace

L3Key l3_key_for(const Identification& result) {
    L3Key key;
    if (result.candidates.empty()) return key;  // nothing identified: never reported
    const Candidate& best = result.candidates.front();
    // A bios is not run on its own, a name relation shares no file, and a name that is not a set
    // name would carry the user's own file name: none of them is a sample.
    if (best.bios || best.relation_only || best.matched == 0 || !reportable_set_name(best.set)) return key;

    if (best.confidence == Confidence::certain && !best.crc_set_hash.empty()) {
        key.romset = best.set;
        key.hash_algo = kSetHashAlgo;
        key.hash = best.crc_set_hash;
    } else if (!result.archive_hash.empty()) {
        // Not the dat's set exactly: the content is what the archive holds, named after the set
        // it was identified as, never after the file.
        key.romset = best.set;
        key.hash_algo = kArchiveHashAlgo;
        key.hash = result.archive_hash;
    }
    return key;
}

void apply_l3(Identification& result, const L3Results& results) {
    CoreChoice& choice = result.core_choice;
    if (results.empty() || choice.options.empty()) return;
    const L3Key key = l3_key_for(result);
    if (key.hash.empty()) return;

    bool any_fail = false;
    bool any_high = false;
    bool any_other = false;
    for (CoreOption& option : choice.options) {
        L3Verdict verdict;
        // The exact content first; any version of the set only when this content has no line.
        if (!results.find(key.romset, key.hash_algo, key.hash, option.core, verdict) &&
            !results.find_rollup(key.romset, option.core, verdict)) {
            any_other = true;
            continue;
        }
        option.l3_verdict = verdict.verdict;
        option.l3_users = verdict.users;
        option.l3_installs = verdict.installs;
        option.l3_scope = verdict.scope;
        if (verdict.verdict == "fails") any_fail = true;
        else if (verdict.verdict == "high") any_high = true;
        else any_other = true;
    }
    // Something to move only when a core is proven (it goes first) or a core fails and another
    // one is left to take its place (it goes last).
    if (!any_high && !(any_fail && (any_other || any_high))) return;

    // Proven first, then everything real runs said nothing against, then what fails. The sort is
    // stable, so cores within a group keep the order L2 gave them.
    auto tier = [](const CoreOption& option) {
        if (option.l3_verdict == "high") return 0;
        return option.l3_verdict == "fails" ? 2 : 1;
    };
    const std::string first = choice.options.front().core;
    std::stable_sort(choice.options.begin(), choice.options.end(),
                     [&tier](const CoreOption& a, const CoreOption& b) { return tier(a) < tier(b); });
    auto add_note = [&choice](const Message& note) {
        const bool already = std::any_of(choice.notes.begin(), choice.notes.end(), [&note](const Message& m) {
            return m.code == note.code && m.args == note.args;
        });
        if (!already) choice.notes.push_back(note);
    };
    for (const CoreOption& option : choice.options) {
        if (option.l3_verdict == "fails") {
            add_note(make_message(option.l3_scope == "rollup" ? "l3_fails_on_core_rollup" : "l3_fails_on_core",
                                  {option.core, std::to_string(option.l3_users)}));
        } else if (option.l3_verdict == "high" && option.core != first) {
            add_note(make_message("l3_proven_on_core", {option.core, std::to_string(option.l3_users)}));
        }
    }
    choice.note = render_english(choice.notes);
    if (choice.options.front().core != first && !choice.core.empty()) {
        choice.core = choice.options.front().core;
        choice.verified = choice.options.front().verified;  // the flag belongs to the core now first
    }
}

}  // namespace poniaident
