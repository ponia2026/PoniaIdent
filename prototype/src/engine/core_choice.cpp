// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/core_choice.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>

namespace poniaident {
namespace {

struct SystemDefault {
    const char* system;
    const char* core;
};

// Default core per hardware family. Only the arcade side matters for a romset tool today,
// the console entries are here so the table stays the single place that answers
// "system -> core" for the whole front end.
const SystemDefault kSystemDefaults[] = {
    {"neogeo", "fbneo"}, {"cps1", "fbneo"}, {"cps2", "fbneo"}, {"cps3", "fbneo"},
    {"fbneo", "fbneo"}, {"pgm", "fbneo"}, {"pgm2", "fbneo"}, {"cave", "fbneo"},
    {"toaplan", "fbneo"}, {"psikyo", "fbneo"}, {"irem", "fbneo"}, {"nmk16", "fbneo"},
    {"taito-f2", "fbneo"}, {"taito-f3", "fbneo"}, {"sega-system1", "fbneo"},
    {"sega-system16", "fbneo"}, {"sega-system18", "fbneo"}, {"sega-system24", "fbneo"},
    {"sega-system32", "fbneo"}, {"sega-model1", "fbneo"}, {"sega-model2", "fbneo"},
    {"sega-model3", "fbneo"}, {"sega-naomi", "fbneo"}, {"sega-stv", "fbneo"},
    {"konami", "fbneo"}, {"williams", "fbneo"}, {"midway", "fbneo"}, {"atari", "fbneo"},
    {"deco", "fbneo"}, {"jaleco", "fbneo"}, {"capcom", "fbneo"}, {"dataeast", "fbneo"},
    {"mame", "mamearcade"},
};

struct TargetRule {
    Target target;
    const char* system;
    const char* core;  // "" = the system is not offered on that target
};

const TargetRule kTargetRules[] = {
    // 32-bit ARM: full MAME does not fit the address space, mame2003_plus stands in for it.
    {Target::LinuxArm32, "mame", "mame2003_plus"},
    // Full MAME needs a 64-bit address space everywhere else; the other targets keep it.
};

struct CoreFacts {
    const char* id;
    bool noncommercial;  // cannot be bundled in the installer, first download only
};

const CoreFacts kCoreFacts[] = {
    {"fceumm", false}, {"gambatte", false}, {"mgba", false}, {"melonds", false},
    {"melondsds", false}, {"desmume2015", false}, {"snes9x", true},
    {"genesis_plus_gx", true}, {"mednafen_pce_fast", false}, {"mednafen_pce", false},
    {"fbneo", true}, {"mame2003_plus", true}, {"mame2010", true}, {"mamearcade", false},
    {"mupen64plus_next", false}, {"pcsx_rearmed", false}, {"flycast", false},
    {"ppsspp", false}, {"dolphin", false}, {"yabasanshiro", false}, {"stella", false},
    {"a5200", false}, {"prosystem", false}, {"fake08", false}, {"retro8", false},
    {"applewin", false}, {"dosbox_pure", false},
};

const SystemDefault* find_default(const std::string& system) {
    for (const SystemDefault& row : kSystemDefaults) {
        if (system == row.system) return &row;
    }
    return nullptr;
}

const CoreFacts* find_core(const std::string& core) {
    for (const CoreFacts& row : kCoreFacts) {
        if (core == row.id) return &row;
    }
    return nullptr;
}

}  // namespace

const char* target_name(Target target) {
    switch (target) {
        case Target::LinuxX64: return "linux-x86_64";
        case Target::LinuxArm64: return "linux-arm64";
        case Target::LinuxArm32: return "linux-armhf";
        case Target::AndroidV8a: return "android-v8a";
        case Target::AndroidV7a: return "android-v7a";
    }
    return "android-v7a";
}

bool parse_target(const std::string& name, Target& out) {
    std::string key;
    for (char c : name) key += (c == '_' ? '-' : static_cast<char>(std::tolower(c)));
    if (key == "linux-x86-64" || key == "linux-x64" || key == "linux-amd64") { out = Target::LinuxX64; return true; }
    if (key == "linux-arm64" || key == "arm64") { out = Target::LinuxArm64; return true; }
    if (key == "linux-armhf" || key == "linux-arm32" || key == "arm32" || key == "armhf") { out = Target::LinuxArm32; return true; }
    if (key == "android-v8a" || key == "v8a" || key == "arm64-v8a") { out = Target::AndroidV8a; return true; }
    if (key == "android-v7a" || key == "v7a" || key == "armeabi-v7a") { out = Target::AndroidV7a; return true; }
    return false;
}

std::string default_core_for_system(const std::string& system, Target target) {
    if (system.empty()) return "";
    for (const TargetRule& rule : kTargetRules) {
        if (rule.target == target && system == rule.system) return rule.core;
    }
    const SystemDefault* row = find_default(system);
    return row ? row->core : "";
}

bool core_exists(const std::string& core) { return find_core(core) != nullptr; }

bool core_needs_first_download(const std::string& core) {
    const CoreFacts* row = find_core(core);
    return row && row->noncommercial;
}

void append_fallbacks(CoreChoice& choice, Target target, std::size_t max_options) {
    // Without any core context the archive is not known to be an arcade romset at all.
    if (choice.core.empty() && choice.options.empty()) return;

    auto has = [&choice](const std::string& core) {
        return std::any_of(choice.options.begin(), choice.options.end(),
                           [&core](const CoreOption& o) { return o.core == core; });
    };
    auto add_guess = [&](const std::string& core) {
        if (choice.options.size() >= max_options || core.empty() || has(core)) return;
        if (!core_exists(core)) return;
        CoreOption option;
        option.core = core;
        option.dat = core;
        option.available = true;
        option.first_download = core_needs_first_download(core);
        option.guess = true;
        choice.options.push_back(option);
    };

    // The collection level answer is itself a guess; list it as the first blind option.
    add_guess(choice.core);

    // Full MAME needs a 64-bit address space, so 32-bit targets never get it as a fallback.
    const bool narrow = target == Target::LinuxArm32 || target == Target::AndroidV7a;
    static const char* const kGeneral[] = {"fbneo", "mame2003_plus", "mame2010", "mamearcade"};
    for (const char* core : kGeneral) {
        if (narrow && std::string(core) == "mamearcade") continue;
        add_guess(core);
    }
}

CoreChoice choose_core(const std::vector<Candidate>& candidates, Target target) {
    CoreChoice choice;

    for (const Candidate& candidate : candidates) {
        // A set name with no matched file behind it is not an answer to "which core". A name
        // relation is even weaker than that, so it never gets one.
        if (candidate.relation_only) continue;
        // "The dat has no such set, but this is the closest thing in it" is not an answer to
        // which core: the archive is a different game. A byte-identical copy under another
        // name is the one exception, because that content really does run.
        if (candidate.alias && !candidate.alias_exact) continue;
        if (candidate.identifying == 0 || candidate.core.empty()) continue;

        // Three candidates from the same dat all name the same .so; the user has one question,
        // so one entry per core, keeping the best supported one.
        auto existing = std::find_if(choice.options.begin(), choice.options.end(),
                                     [&candidate](const CoreOption& option) {
                                         return option.core == candidate.core;
                                     });
        CoreOption option;
        option.core = candidate.core;
        option.dat = candidate.core;
        option.score = candidate.score;
        option.completeness = candidate.completeness;
        option.matched = candidate.matched;
        option.expected = candidate.expected;
        option.certain = candidate.confidence == Confidence::certain;
        option.driver_status = candidate.driver_status;
        // Only a known-bad dump is worth a warning; a nodump entry is usually a protection chip
        // or prom the core does not need, and raiden or shuuz run fine with them.
        option.flawed_dump = candidate.baddump > 0;
        // Certain and complete both mean "this core will take the romset"; a set that is only
        // missing an optional bios revision is still a certain match.
        // A split package matches its own files, but it still needs the parent zip next to it,
        // so it is not "ready to run" and must not be sold as verified.
        option.verified = !candidate.split_package && !candidate.revised &&
                          (candidate.completeness >= 1.0 - 1e-9 || option.certain);
        option.needs_parent = !candidate.needs_parent.empty();
        option.renamed = candidate.alias_exact;
        option.wrong_system = candidate.wrong_system;
        option.available = core_exists(candidate.core);
        option.first_download = core_needs_first_download(candidate.core);

        if (existing == choice.options.end()) {
            choice.options.push_back(option);
        } else if (option.verified && !existing->verified) {
            *existing = option;
        } else if (option.verified == existing->verified && option.score > existing->score) {
            *existing = option;
        }
    }
    if (choice.options.empty()) return choice;

    const std::string system = candidates.front().system;
    const std::string preferred = default_core_for_system(system, target);

    // Verified first, then the front end's default core for this hardware, then score.
    // A set its own dat calls "preliminary" is one that core cannot play properly, however
    // complete the files are; it only wins when no other core has anything better.
    auto rank = [&preferred](const CoreOption& option) {
        int value = option.verified ? 4 : 0;
        if (!preferred.empty() && option.core == preferred) value += 2;
        if (option.driver_status == "preliminary") value -= 7;
        return value;
    };
    std::size_t best = 0;
    for (std::size_t i = 1; i < choice.options.size(); ++i) {
        const int rank_new = rank(choice.options[i]);
        const int rank_old = rank(choice.options[best]);
        if (rank_new > rank_old ||
            (rank_new == rank_old && choice.options[i].score > choice.options[best].score)) {
            best = i;
        }
    }

    // Best answer first, the rest stays visible as "this also runs there".
    std::stable_sort(choice.options.begin(), choice.options.end(),
                     [&rank](const CoreOption& a, const CoreOption& b) {
                         if (rank(a) != rank(b)) return rank(a) > rank(b);
                         return a.score > b.score;
                     });

    const CoreOption& winner = choice.options.front();
    (void)best;
    choice.core = winner.core;
    choice.verified = winner.verified;

    if (!winner.available) {
        choice.reason = "此核心不在 App 的清單裡";
        return choice;
    }

    if (candidates.front().revised) {
        choice.reason = "檔名是 " + candidates.front().set + " 的改版（" +
                        std::to_string(candidates.front().changed) + " 個檔內容不同），先試 " +
                        winner.core;
        choice.note = "改過的檔可能讓核心因 CRC 檢查拒載；跑不起來就換回原版 romset";
    } else if (winner.needs_parent) {
        choice.reason = "差異檔全對（" + std::to_string(winner.matched) + "/" +
                        std::to_string(winner.expected) + "），但缺 parent zip，補齊才能跑";
    } else if (winner.renamed) {
        choice.reason = "內容與 " + winner.dat + " 的 set 完全相同，只是檔名不同，可直接跑";
    } else if (winner.certain) {
        choice.reason = "romset 與 " + winner.dat + " 的 dat 吻合，可直接跑";
    } else if (winner.verified) {
        choice.reason = "romset 與 " + winner.dat + " 的 dat 完整吻合";
    } else if (winner.completeness >= 0.6) {
        choice.reason = "與 " + winner.dat + " 的 dat 高度吻合（" + std::to_string(winner.matched) +
                        "/" + std::to_string(winner.expected) + "）";
    } else {
        choice.reason = "只有 " + std::to_string(winner.matched) + "/" +
                        std::to_string(winner.expected) + " 對上 " + winner.dat + " 的 dat";
    }

    if (winner.driver_status == "preliminary") {
        const std::string text = winner.core + " 的 dat 標示這款為 preliminary（模擬不完整）";
        choice.note = choice.note.empty() ? text : choice.note + "；" + text;
    } else if (winner.driver_status == "imperfect") {
        const std::string text = winner.core + " 的 dat 標示這款為 imperfect（可玩但有缺陷）";
        choice.note = choice.note.empty() ? text : choice.note + "；" + text;
    }
    if (winner.flawed_dump) {
        const std::string text = "dat 標示這款有已知的壞 dump 檔";
        choice.note = choice.note.empty() ? text : choice.note + "；" + text;
    }
    if (winner.wrong_system) {
        choice.note = "這包不屬於這個資料夾的系統，屬於另一份 dat；放到對的系統資料夾才不會白跑";
    }
    if (winner.first_download) {
        const std::string text = "此核心為非商業授權，只能首次下載，不能隨包";
        choice.note = choice.note.empty() ? text : choice.note + "；" + text;
    }
    if (!preferred.empty() && preferred != winner.core) {
        if (choice.note.empty()) {
            choice.note = "App 對 " + system + " 的預設核心是 " + preferred + "，但這包是 " +
                          winner.core + " 的 romset";
        } else {
            choice.note += "；App 對 " + system + " 的預設核心是 " + preferred;
        }
    }
    return choice;
}

}  // namespace poniaident
