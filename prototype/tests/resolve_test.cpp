// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// resolve_core: the layers L0 to L3 combined into one answer, each later layer outweighing the
// earlier ones.
#include <cstdio>
#include <string>
#include <vector>

#include "poniaident/resolve.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

using namespace poniaident;

Declaration declared(const char* core, const char* source) {
    Declaration d;
    d.core = core;
    d.source = source;
    d.confidence = "high";
    return d;
}

CoreOption option(const char* core, bool verified, double completeness) {
    CoreOption o;
    o.core = core;
    o.verified = verified;
    o.completeness = completeness;
    return o;
}

Identification identified(const char* set, const char* hash, std::vector<CoreOption> options) {
    Identification id;
    Candidate c;
    c.set = set;
    c.confidence = Confidence::certain;
    c.crc_set_hash = hash;
    c.matched = 10;
    id.candidates.push_back(c);
    id.core_choice.options = std::move(options);
    return id;
}

const char* kHeader = "romset\thash_algo\thash\tcore\tok\tfails\n";

bool has_note(const Resolution& r, const char* code) {
    for (const Message& note : r.notes) {
        if (note.code == code) return true;
    }
    return false;
}

}  // namespace

int main() {
    const Platform stv = platform_from_sourcefile("sega/stv.cpp");
    const Platform pacman = platform_from_sourcefile("pacman/pacman.cpp");
    const std::string set_algo = kSetHashAlgo;

    // Nothing at all: no core, and it says so.
    {
        ResolveInput in;
        in.path = "x.zip";
        const Resolution r = resolve_core(in);
        check(r.core.empty() && r.confidence == "none" && r.options.empty(), "no layer, no core");
        check(r.reason_msg.code == "resolve_none", "no layer says why");
        check(r.layers.size() == 4, "every layer is listed");
    }

    // L0 alone: the collection's declared core, a default and nothing more.
    {
        const Declaration d = declared("mamearcade", "pegasus-collection");
        ResolveInput in;
        in.path = "/roms/batmanfr.zip";
        in.declaration = &d;
        const Resolution r = resolve_core(in);
        check(r.core == "mamearcade" && r.decided_by == Layer::L0, "L0 gives the declared core");
        check(r.confidence == "low" && r.points == 2, "a collection default is low confidence");
        check(r.reason_msg.code == "resolve_declared", "reason: declared");
    }

    // L1 outweighs a collection default when it has a rule for the driver.
    {
        const Declaration d = declared("mamearcade", "pegasus-collection");
        ResolveInput in;
        in.path = "/roms/batmanfr.zip";
        in.declaration = &d;
        in.platform = &stv;
        in.max_layer = Layer::L0;
        check(resolve_core(in).core == "mamearcade", "stopping at L0 keeps the declared core");
        in.max_layer = Layer::L1;
        const Resolution r = resolve_core(in);
        check(r.core == "mame2003_plus" && r.decided_by == Layer::L1, "an L1 driver rule replaces the collection default");
        check(has_note(r, "resolve_replaces_declared"), "the replacement is explained");
        check(r.layers[0].core == "mamearcade" && r.layers[1].core == "mame2003_plus", "every layer shows its own answer");
        check(r.reason_msg.code == "resolve_rule", "reason: driver rule");
    }

    // The general L1 order only breaks ties; it never replaces what the front end declared.
    {
        const Declaration d = declared("fbneo", "pegasus-collection");
        ResolveInput in;
        in.path = "/roms/pacman.zip";
        in.declaration = &d;
        in.platform = &pacman;
        const Resolution r = resolve_core(in);
        check(r.core == "fbneo" && r.options.front().declared, "the general order does not replace a declaration");
        check(r.confidence == "low" && r.points == 2, "a default that L1 ranks second is still only a default");
    }
    {
        ResolveInput in;
        in.path = "/roms/pacman.zip";
        in.platform = &pacman;
        const Resolution r = resolve_core(in);
        check(r.core == "mamearcade" && r.confidence == "low" && r.reason_msg.code == "resolve_default",
              "with only L1 the general order decides: full MAME first");
        in.allow_full_mame = false;
        check(resolve_core(in).core == "fbneo", "no full MAME: the next core");
        in.allow_full_mame = true;
        in.target = Target::AndroidV7a;
        check(resolve_core(in).core == "mamearcade", "a 32-bit build follows the same rules");
        L3Results failing;
        failing.load_text("romset\thash_algo\thash\tcore\tok\tfails\ttarget\n"
                          "pacman\t" + set_algo + "\tolder\tmamearcade\t0\t3\tandroid-v7a\n");
        in.l3 = &failing;
        check(resolve_core(in).core == "fbneo", "the build's own runs are what move full MAME back");
    }

    // L2 says the files are right, not that the core starts them: it never reorders what L0 and
    // L1 gave, it is shown on the cores and it raises the confidence of the first one.
    {
        ResolveInput in;
        in.path = "/roms/pacman.zip";
        in.platform = &pacman;
        const Identification id = identified("pacman", "h0", {option("mamearcade", false, 0.7), option("fbneo", true, 1.0)});
        in.identification = &id;
        const Resolution r = resolve_core(in);
        check(r.core == "mamearcade" && r.decided_by == Layer::L1, "a dat match of another core does not reorder");
        check(r.options.front().l2 == "partial" && r.options[1].core == "fbneo" && r.options[1].l2 == "verified",
              "every core shows its dat match");
        check(r.layers[2].used && !r.layers[3].used, "L2 was used, L3 had no input");

        const Identification own = identified("pacman", "h0", {option("mamearcade", true, 1.0)});
        in.identification = &own;
        in.max_layer = Layer::L1;
        const std::string before = resolve_core(in).confidence;
        in.max_layer = Layer::L2;
        const Resolution confirmed = resolve_core(in);
        check(before == "low" && confirmed.core == "mamearcade" && confirmed.confidence == "medium",
              "a dat match of the first core raises the confidence");
    }

    // Between cores that are otherwise level, the better dat match goes first.
    {
        ResolveInput in;
        in.path = "/roms/unknown.zip";
        const Identification id = identified("unknown", "h3", {option("mame2010", false, 0.7), option("fbneo", true, 1.0)});
        in.identification = &id;
        const Resolution r = resolve_core(in);
        check(r.core == "fbneo" && r.decided_by == Layer::L2 && r.reason_msg.code == "resolve_verified",
              "a tie is broken by the dat match");
    }

    // L2 against a driver rule: another core's dat match never unseats the rule's core, with or
    // without a match of its own; only real runs do.
    {
        ResolveInput in;
        in.path = "/roms/batmanfr.zip";
        in.platform = &stv;
        const Identification both = identified("batmanfr", "h1",
                                               {option("mamearcade", true, 1.0), option("mame2003_plus", true, 1.0)});
        in.identification = &both;
        const Resolution kept = resolve_core(in);
        check(kept.core == "mame2003_plus" && kept.decided_by == Layer::L1, "a rule core whose dat matches stays first");
        const Identification only_full = identified("batmanfr", "h1", {option("mamearcade", true, 1.0)});
        in.identification = &only_full;
        const Resolution alone = resolve_core(in);
        check(alone.core == "mame2003_plus" && alone.decided_by == Layer::L1,
              "a rule core stays first even when only another core's dat matches");

        // A partial match of one core does not replace a declared core.
        const Declaration d = declared("mamearcade", "pegasus-collection");
        ResolveInput hack;
        hack.path = "/roms/sf2m4.zip";
        hack.declaration = &d;
        const Identification partial = identified("sf2m4", "h2", {option("mame2003_plus", false, 0.8)});
        hack.identification = &partial;
        check(resolve_core(hack).core == "mamearcade", "a partial match only breaks ties");
    }

    // A blind fallback offered by L2 is not evidence.
    {
        ResolveInput in;
        in.path = "/roms/pacman.zip";
        in.platform = &pacman;
        CoreOption guess = option("mame2010", false, 0.0);
        guess.guess = true;
        const Identification id = identified("pacman", "h0", {guess});
        in.identification = &id;
        const Resolution r = resolve_core(in);
        check(r.core == "mamearcade" && r.options.back().l2.empty(), "a blind fallback does not outweigh the platform order");
    }

    // L3: real runs outweigh a dat match.
    {
        L3Results results;
        results.load_text(std::string(kHeader) + "x\t" + set_algo + "\th\tmame2010\t5\t0\n");
        const Declaration d = declared("mamearcade", "pegasus-collection");
        const Identification id = identified("x", "h", {option("mamearcade", true, 1.0), option("mame2010", false, 0.8)});
        ResolveInput in;
        in.path = "/roms/x.zip";
        in.declaration = &d;
        in.platform = &pacman;
        in.identification = &id;
        in.l3 = &results;
        in.max_layer = Layer::L2;
        check(resolve_core(in).core == "mamearcade", "without L3 the verified core wins");
        in.max_layer = Layer::L3;
        const Resolution r = resolve_core(in);
        check(r.core == "mame2010" && r.decided_by == Layer::L3 && r.confidence == "high",
              "a core proven by real runs goes first, with high confidence");
        check(r.reason_msg.code == "resolve_proven", "reason: proven");
    }

    // L3 on another build: runs measured on one build are a hint on another, and say where they come from.
    {
        L3Results results;
        results.load_text("romset\thash_algo\thash\tcore\tok\tfails\ttarget\n"
                          "x\t" + set_algo + "\th\tmame2010\t4\t0\tandroid-v8a\n");
        const Identification id = identified("x", "h", {});
        ResolveInput in;
        in.path = "/roms/x.zip";
        in.platform = &pacman;
        in.identification = &id;
        in.l3 = &results;
        const Resolution here = resolve_core(in);
        check(here.core == "mame2010" && here.confidence == "high" && !here.options.front().l3_other_target,
              "on the build the runs were made on, they prove the core");
        in.target = Target::WindowsX64;
        const Resolution there = resolve_core(in);
        const ResolvedCore& first = there.options.front();
        check(there.core == "mame2010" && first.l3 == "medium" && first.l3_other_target &&
                  first.l3_targets == std::vector<std::string>({"android-v8a"}),
              "on another build they are a medium hint, naming the build they come from");
        check(there.confidence == "low", "and the answer is less sure");
    }

    // L3 failures: an exact failure beats a pinned choice, a rollup failure does not.
    {
        const Declaration pinned = declared("fbneo", "pegasus-game");
        ResolveInput in;
        in.path = "/roms/batmanfr.zip";
        in.declaration = &pinned;
        in.platform = &stv;
        check(resolve_core(in).core == "fbneo" && resolve_core(in).options.front().pinned,
              "a game-level declaration outweighs an L1 rule");
        check(resolve_core(in).confidence == "medium", "pinned alone is medium confidence");

        L3Results rollup;
        rollup.load_text(std::string(kHeader) + "batmanfr\t" + set_algo + "\tolder\tfbneo\t0\t5\n");
        in.l3 = &rollup;
        check(resolve_core(in).core == "fbneo", "an older version failing does not unpin a game-level choice");

        L3Results exact;
        exact.load_text(std::string(kHeader) + "batmanfr\t" + set_algo + "\th9\tfbneo\t0\t5\n");
        const Identification id = identified("batmanfr", "h9", {option("fbneo", true, 1.0)});
        in.l3 = &exact;
        in.identification = &id;
        const Resolution r = resolve_core(in);
        check(r.core == "mame2003_plus" && r.decided_by == Layer::L3, "a failure on this content replaces a pinned core");
        check(has_note(r, "l3_fails_on_core") && has_note(r, "resolve_replaces_declared"), "the failure is explained");
    }

    // L3 without L2: the rollup answers by romset name.
    {
        L3Results rollup;
        rollup.load_text(std::string(kHeader) + "pacman\t" + set_algo + "\tolder\tmamearcade\t0\t5\n");
        ResolveInput in;
        in.path = "C:\\roms\\PACMAN.zip";
        in.platform = &pacman;
        in.l3 = &rollup;
        const Resolution r = resolve_core(in);
        check(r.core == "fbneo" && r.options.back().core == "mamearcade" && r.options.back().l3 == "fails",
              "a rollup failure moves a core last even without L2");
    }

    // A declared core the build cannot run is named, not silently dropped.
    {
        const Declaration d = declared("mamearcade", "pegasus-game");
        ResolveInput in;
        in.path = "/roms/pacman.zip";
        in.declaration = &d;
        in.platform = &pacman;
        in.allow_full_mame = false;
        const Resolution r = resolve_core(in);
        check(r.core == "fbneo" && has_note(r, "resolve_core_unavailable"), "a declared core the build lacks is reported");
    }

    // L2 disagrees with a pinned core: the order stands, the dat's core moves up to second place,
    // the answer is less sure and says what to try.
    {
        const Declaration d = declared("fbneo", "pegasus-game");
        const Identification id = identified("dietgo", "h1", {option("mamearcade", false, 0.7),
                                                              option("fbneo", false, 0.7),
                                                              option("mame2003_plus", true, 1.0)});
        ResolveInput in;
        in.path = "/roms/dietgo.zip";
        in.declaration = &d;
        in.platform = &pacman;
        in.identification = &id;
        in.max_layer = Layer::L2;
        const Resolution r = resolve_core(in);
        check(r.core == "fbneo" && r.decided_by == Layer::L0, "L2 does not replace the pinned core");
        check(r.l2_prefers == "mame2003_plus" && r.options.size() > 1 && r.options[1].core == "mame2003_plus",
              "the core the dat accounts for comes second");
        check(has_note(r, "resolve_l2_prefers"), "the disagreement is explained");
        in.max_layer = Layer::L1;
        const Resolution l1 = resolve_core(in);
        check(l1.l2_prefers.empty(), "below L2 there is no disagreement to report");
        check(std::string(l1.confidence) != "low" || r.confidence == "low", "confidence never rises");
    }

    // A run recorded under the archive's own content counts as exact even when the archive is
    // identified completely (its key is then the dat's set hash).
    {
        Identification id = identified("sf2", "sethash", {option("fbneo", true, 1.0)});
        id.archive_hash = "archhash";
        L3Results l3;
        l3.load_text(std::string(kHeader) + "sf2\t" + kArchiveHashAlgo + "\tarchhash\tfbneo\t1\t0\n");
        ResolveInput in;
        in.path = "/roms/sf2.zip";
        in.identification = &id;
        in.l3 = &l3;
        const Resolution r = resolve_core(in);
        check(!r.options.empty() && r.options.front().core == "fbneo" && r.options.front().l3 == "high" &&
                  r.options.front().l3_scope == "exact",
              "the archive's own hash is an exact match, high");
    }

    if (failures == 0) std::printf("resolve_test: ok\n");
    return failures == 0 ? 0 : 1;
}
