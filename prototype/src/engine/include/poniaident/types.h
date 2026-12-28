// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace poniaident {

enum class Confidence { unknown, weak, probable, certain };

const char* to_string(Confidence value);

// A sentence the engine says to a person, as a stable code plus its values, so that a front
// end can translate it. See messages.h for the code list and the English fallback text.
struct Message {
    std::string code;
    std::vector<std::string> args;
};

// One rom file as described by a dat file.
struct RomDef {
    std::string name;
    std::uint64_t size = 0;
    std::uint32_t crc = 0;
    bool has_crc = false;
    // The dat lists the rom under the set but it is the same file as one of the parent or bios it
    // borrows from (merge="..."): it lives in that zip in a split or merged collection.
    bool merge = false;
};

// One game or machine as described by a dat file.
struct SetDef {
    std::string name;
    std::string parent;      // cloneof: the game this set is a clone of
    std::string romof;       // romof: the bios or parent whose roms this set borrows
    std::string sourcefile;  // MAME driver file, empty for dat files that do not carry it
    std::string title;       // the dat's description of the game, usually the English title
    bool is_bios = false;    // a shared bios or device rom, not a playable game
    // What the dat's authors say about how well the set plays: "good", "imperfect",
    // "preliminary", or empty when the dat does not say.
    std::string driver_status;
    std::size_t baddump = 0;  // roms the dat flags as a known-bad dump
    std::size_t nodump = 0;   // roms the dat lists but nobody has a dump of
    std::vector<RomDef> roms;
};

// One file inside a zip archive, as read from the central directory.
struct ZipEntry {
    std::string name;
    std::uint64_t size = 0;
    std::uint32_t crc = 0;
    bool encrypted = false;
};

struct ZipArchive {
    std::string path;
    std::uint64_t file_size = 0;
    std::vector<ZipEntry> entries;
};

struct Candidate {
    std::string set;
    std::string title;  // the dat's own title for the set, empty when the dat has none
    std::string system;
    std::string core;
    std::string core_reason;  // English text of `reason`
    Message reason;           // why this core / why this answer, translatable
    double completeness = 0.0;  // matched roms / roms the set expects
    double purity = 0.0;        // archive entries that belong to this set / all entries
    double score = 0.0;         // honest match score, shown to the user
    double rank_score = 0.0;    // score plus the name and dat-order nudges used for sorting
    Confidence confidence = Confidence::unknown;
    bool name_match = false;    // set name equals the archive name
    bool bios = false;          // the match is a bios, so the archive is not a game

    // A split romset ships only the files that differ from its parent; the rest lives in the
    // parent zip. Those diff files exist under no other set name, so matching all of them
    // identifies the set, but it cannot run until the parent zip sits next to it.
    bool split_package = false;
    std::string needs_parent;  // parent set whose zip is missing, empty when it is there

    // No single file of the archive is known to any dat; the set name is only a relation
    // ("this is probably a hack of X"). Never an identification, never given a core.
    bool relation_only = false;

    // The archive is named after something no dat describes, so the set name here is only the
    // closest thing in the dat, not the answer. alias_exact means the content is byte for byte
    // that set (a renamed copy) and can run; otherwise the archive is a different game that
    // happens to share files, and it is held at weak with no core.
    bool alias = false;
    bool alias_exact = false;

    // The archive is named after a set and holds (nearly) every rom file name that set lists,
    // but some files have different content: a translation or patch of that game. Nothing
    // is verified byte for byte; `changed` files differ from the dat, `absent` files are not
    // in the archive at all.
    bool revised = false;

    // A merged pack: every file the set needs is here, plus files of its clones and bios. The
    // extras do not stop it loading, so it counts as a complete, certain match.
    bool merged = false;
    std::size_t extras = 0;

    // Taken from the dat, not measured here: how the dat's authors rate this set, and how many of
    // its roms are flagged as bad or missing dumps.
    std::string driver_status;
    std::size_t baddump = 0;
    std::size_t nodump = 0;
    std::size_t changed = 0;
    std::size_t absent = 0;
    std::string dat;  // the dat this candidate came from (its core name)

    // The set's content as that dat defines it (algorithm kSetHashAlgo in l3.h): the key L3 runs
    // are reported and looked up under. It names the dat's set, not this archive, so it stands
    // for what was run only when the archive matches the set completely (confidence certain).
    std::string crc_set_hash;

    // The collection says this folder is MAME, but the set is only in an FBNeo dat.
    bool wrong_system = false;
    std::size_t matched = 0;
    std::size_t inherited = 0;            // roms borrowed from a parent or bios zip
    std::vector<std::string> inherited_from;  // the zips that supplied them
    std::size_t identifying = 0;  // matched roms that are not shared hardware files
    std::size_t expected = 0;
    std::vector<std::string> missing;

    // Files are missing from this archive, but they are not lost: they live in another zip
    // the folder does not have. Naming that zip is what turns "21 files missing" into
    // "copy 1944.zip next to it".
    struct MissingGroup {
        std::string set;
        std::size_t count = 0;
        bool bios = false;
    };
    std::vector<MissingGroup> needs;

    // Every name of `missing`, with the set it belongs to: this set itself (`own`), or the parent or
    // bios that defines that rom and whose zip did not supply it. A front end matches the file names
    // a core reports against this to tell "the archive lacks its own files" from "a dependency was
    // not given" (METADATA.md section 5).
    struct MissingRom {
        std::string name;
        std::string owner;
        bool own = false;
        bool bios = false;
        std::uint64_t size = 0;  // what the dat says the rom is, to look for it in another zip
        std::uint32_t crc = 0;
    };
    std::vector<MissingRom> missing_by;

    // Every rom of a parent or bios this set lists that neither the archive nor that set's zip
    // supplied, including bios revisions `missing` leaves out because the bios zip is there with
    // others. Per dependency, it is what a core using this dat may still ask for
    // (DependencyNeed::incomplete_for).
    std::vector<MissingRom> unsupplied;
};

// One core the romset could be run with, and how well that was verified.
struct CoreOption {
    std::string core;
    std::string dat;
    double score = 0.0;
    double completeness = 0.0;
    std::size_t matched = 0;
    std::size_t expected = 0;
    bool verified = false;        // this core's dat fully accounts for the archive
    bool certain = false;         // the candidate itself is a certain match
    bool available = false;       // the front end can provide this core at all
    bool first_download = false;  // non-commercial license: first download only
    bool needs_parent = false;    // a split package: the parent zip is still missing
    bool renamed = false;         // the same content under a file name no dat uses
    bool wrong_system = false;    // the set belongs to another dat family than the folder's
    std::string driver_status;    // the dat's own rating of the set on this core
    bool flawed_dump = false;     // the dat flags a bad or missing dump in this set
    bool guess = false;           // no dat vouches for this core; a blind fallback to try last
    // What real runs recorded for this content on this core (empty when nothing was loaded or
    // recorded): high, medium or fails, from how many runs started (l3_ok) and did not (l3_fails).
    // l3_scope is "exact" (this content) or "rollup" (some version of this set, after a dat update
    // changed the content key; never better than medium).
    std::string l3_verdict;
    unsigned l3_ok = 0;
    unsigned l3_fails = 0;
    std::string l3_scope;
    // The builds those runs were on ("android-v8a"), for a front end to say where it was tested,
    // and whether none of them is the build asked for (then never better than medium).
    std::vector<std::string> l3_targets;
    bool l3_other_target = false;
};

// The answer to "which .so do I run", and what it rests on.
struct CoreChoice {
    std::string core;
    std::string reason;  // English text of reason_msg, for the command line
    std::string note;    // English text of the notes, joined
    Message reason_msg;               // why this core, translatable
    std::vector<Message> notes;       // extra remarks, translatable
    bool verified = false;  // the romset itself was verified against that core's dat
    bool inferred = false;  // only the collection level fallback says so
    std::vector<CoreOption> options;  // best first, every core that matched files
};

struct Identification {
    std::string path;
    std::string dat_core;  // core implied by the dat that produced the match
    std::size_t entry_count = 0;
    // What the archive itself holds (algorithm kArchiveHashAlgo in l3.h): the L3 key to report
    // under when no candidate matches completely. Empty for an archive with no file entries.
    std::string archive_hash;
    std::vector<Candidate> candidates;  // best first, at most three
    CoreChoice core_choice;             // which core to launch, with its evidence
    // The archive as a whole is a bios package (not a game): the best candidate is a bios set and
    // either the archive carries that set's name or the match is certain. Candidate::bios alone only
    // says the candidate is a bios set; a game packed together with its bios files matches one too.
    bool is_bios = false;
    // The best candidate is a bios set but the archive is not one: it holds bios files next to
    // something else (typically a game with its bios packed in). Treat it as a game.
    bool bundled_bios = false;
    bool has_match() const { return !candidates.empty(); }
};

}  // namespace poniaident
