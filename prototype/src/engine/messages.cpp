// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/messages.h"

#include <cstring>

namespace poniaident {
namespace {

struct Template {
    const char* code;
    const char* text;  // {0}, {1}... are replaced by the message arguments
};

// The code list is part of the public contract: front ends key their translations on it, so a
// code is never reused for a different meaning.
const Template kTemplates[] = {
    // Why this core (CoreChoice::reason)
    {"core_not_in_app", "this core is not in the application's core list"},
    {"full_mame_off",
     "only the full MAME core verifies this romset and it is switched off; try {0} (blind guess)"},
    {"revision_of_set", "named after set {0}; {1} file(s) differ (a translation or patch?); try {2}"},
    {"diff_pack_needs_parent", "all {0}/{1} of its own files match, but the parent zip is missing"},
    {"renamed_copy", "content is identical to a set of the {0} dat; only the file name differs"},
    {"matches_dat", "the romset matches the {0} dat"},
    {"matches_dat_completely", "the romset matches the {0} dat completely"},
    {"close_match", "a close match to the {0} dat ({1}/{2} files)"},
    {"partial_match", "only {0}/{1} files match the {2} dat"},
    {"bios_not_a_game", "a bios zip, not a game: no core to choose (other romsets use it)"},
    {"inferred_from_folder",
     "no dat knows this archive; {0}/{1} runnable files in the same folder are {2} romsets, try it"},

    // Extra remarks (CoreChoice::notes)
    {"revision_may_be_rejected",
     "the changed files may make the core reject the game on a checksum test; if it will not "
     "start, use the original romset"},
    {"rated_preliminary", "the {0} dat rates this game preliminary (emulation is incomplete)"},
    {"rated_imperfect", "the {0} dat rates this game imperfect (playable, with flaws)"},
    {"known_bad_dump", "the dat flags a known-bad dump in this set"},
    {"other_system", "this archive belongs to another system than this folder; it is in a different dat"},
    {"core_first_download", "this core is non-commercial: first download only, it cannot be bundled"},
    {"default_core_differs", "the application's default core for {0} is {1}, but this romset is for {2}"},
    {"inferred_may_be_unknown",
     "if it will not run, the archive is truly unknown, not just a different version"},
    {"l3_fails_on_core",
     "real runs show that this content does not start on {0} ({1} runs); it is tried after the others"},
    {"l3_fails_on_core_rollup",
     "real runs show that an older version of this set does not start on {0} ({1} runs); it is tried after "
     "the others"},
    {"l3_proven_on_core", "real runs show that this content starts on {0} ({1} runs); it is tried first"},

    // Why this core, from every layer together (Resolution::reason)
    {"resolve_proven", "real runs show that this content starts on {0} ({1} runs)"},
    {"resolve_pinned", "the front end names {0} for this game itself"},
    {"resolve_verified", "the {0} dat accounts for the archive completely"},
    {"resolve_rule", "{0} is the first core for the {1} board"},
    {"resolve_declared", "the front end declares {0} for this collection"},
    {"resolve_default", "{0} is the first core of the general {1} order"},
    {"resolve_none", "nothing vouches for any core; a blind try"},
    {"resolve_replaces_declared", "{0} replaces the declared core {1}; decided by {2}"},
    {"resolve_core_unavailable", "the declared core {0} does not run on this build"},
    {"resolve_l2_prefers", "the {0} dat accounts for the archive and the {1} dat does not: try {0} if {1} does not start"},

    // Why this candidate (Candidate::reason)
    {"matched_dat_no_driver", "matched the {0} dat; no loaded dat knows this driver"},
    {"matched_dat_driver_from", "matched the {0} dat; driver {1} comes from the {2} dat"},
    {"matched_dat_family", "matched the {0} dat ({1} hardware)"},
    {"matched_dat_driver", "matched the {0} dat (driver {1})"},
    {"name_relation_only", "no file shared with the {0} dat; a name relation only"},
    {"alias_identical", "the file name is not a set name in the dat; the content is identical to {0}"},
    {"alias_closest", "the dat has no set {0}; the closest is {1} ({2}/{3} files)"},
    {"other_dat_family", "not in the {0} dat; this is a set of {1}"},
    {"name_but_few_files",
     "named {0}, but only {1}/{2} files match; it may be another version ({3} fits better)"},
    {"revision_candidate",
     "the name equals set {0}, but {1} file(s) differ (a translation or patch?); the core may "
     "reject it on a checksum test"},
};

}  // namespace

Message make_message(const std::string& code, std::vector<std::string> args) {
    Message message;
    message.code = code;
    message.args = std::move(args);
    return message;
}

std::string render_english(const Message& message) {
    const char* text = nullptr;
    for (const Template& entry : kTemplates) {
        if (message.code == entry.code) {
            text = entry.text;
            break;
        }
    }
    if (!text) {
        std::string out = message.code;
        for (const std::string& arg : message.args) out += " " + arg;
        return out;
    }

    std::string out;
    for (const char* p = text; *p; ++p) {
        if (*p == '{' && p[1] >= '0' && p[1] <= '9' && p[2] == '}') {
            const std::size_t index = static_cast<std::size_t>(p[1] - '0');
            if (index < message.args.size()) out += message.args[index];
            p += 2;
        } else {
            out.push_back(*p);
        }
    }
    return out;
}

std::string render_english(const std::vector<Message>& messages) {
    std::string out;
    for (const Message& message : messages) {
        if (!out.empty()) out += "; ";
        out += render_english(message);
    }
    return out;
}

}  // namespace poniaident
