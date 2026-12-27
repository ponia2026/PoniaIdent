// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// The one answer to "which core runs this ROM", built from every layer the front end can afford.
//
//   L0  what the front end itself declares (a Pegasus launch, an EmuELEC gamelist <core>)
//   L1  the romset's name -> its driver -> a core order for that hardware
//   L2  the archive's content against the dats of each core
//   L3  what real runs reported for this content on each core
//
// A front end picks how deep to go with `max_layer`: L0 costs nothing, L1 adds a lookup in a
// 1 MB index, L2 opens the archive and needs the answer pack, L3 needs L2's content key (or, with
// no L2, only the romset name) and the published results. Every layer a front end leaves out is
// simply absent from the answer; the layers below still give one.
//
// L0, L1 and L3 add evidence and a later one outweighs an earlier one, because its evidence is
// closer to "this runs"; L2 stands beside them:
//
//   L0  pinned (a game-level launch or <core>)      +900   the user's own choice for this game
//       declared for the whole collection            +5    a default, any later layer can replace it
//       offered as a candidate                       +3 / +1
//   L1  first core of a driver rule / next ones       +300 / +100 / +50 / +25
//       first core of the general order / next ones   +4 / +3 / +2 / +1
//       A driver rule is about what a core can run, which no dat says (a core often starts a
//       romset its own dat does not describe), so only real runs move its first core.
//   L2  no score. A dat match says the files are right for that dat, not that the core starts
//       them: cores run romsets their dat does not describe (translations, hacks, other dat
//       versions) and fail on boards their dat lists in full. L2 is shown on every core, raises
//       the confidence of the first one, and decides only between cores that are otherwise level.
//       Its own job is the content: what is missing, which set it really is, the L3 key.
//   L3  real runs on this build (`target`): high +1000, medium +300, fails -1500. Runs of an older
//       version of the set, or on other builds only (a core build differs between them), weigh
//       less: medium +150, fails -500, which does not unseat a game-level declaration; they are
//       never high.
//
// Cores are ordered by their total, best first; a tie keeps the order the layers gave them. The
// answer also says how sure it is (`confidence`) and which layer decided the first core.

#include <string>
#include <vector>

#include "poniaident/core_choice.h"
#include "poniaident/declaration.h"
#include "poniaident/l3.h"
#include "poniaident/messages.h"
#include "poniaident/platform.h"
#include "poniaident/types.h"

namespace poniaident {

enum class Layer { L0 = 0, L1 = 1, L2 = 2, L3 = 3 };

// "L0" .. "L3".
const char* layer_name(Layer layer);

// One real run of this game on a core, as a front end recorded it (the metadata's x-core-tested,
// see METADATA.md).
struct TestedCore {
    std::string core;
    std::string target;  // the build it ran on (target_name() spelling); empty = not recorded
    bool ok = false;     // the core started the game and ran it
};

struct ResolveInput {
    std::string path;  // the archive path, or just its name; L1 and the L3 rollup go by the name
    Target target = Target::AndroidV8a;
    // Use no layer above this one, even when its data is given.
    Layer max_layer = Layer::L3;
    // The front end ships the full MAME core on this build. Nothing else keeps it out: how it runs
    // on a build (32-bit ones included) is what the build's L3 runs say.
    bool allow_full_mame = true;
    // Each layer's input is optional; a null pointer means the layer has nothing to say.
    const Declaration* declaration = nullptr;       // L0: this game's declaration
    const Platform* platform = nullptr;             // L1: PlatformIndex::classify() of the name
    const Identification* identification = nullptr; // L2: Identifier::identify() of the archive
    const L3Results* l3 = nullptr;                  // L3: dat/l3/l3_results.tsv, read for `target`
    // L3 for this game alone: its own runs. For a core they cover they replace the results file,
    // read for `target` the same way (another build's runs only: flagged, never high). Scope "game".
    std::vector<TestedCore> tested;
};

struct ResolvedCore {
    std::string core;
    int score = 0;
    bool declared = false;  // L0 names it, for this game or for the collection
    bool pinned = false;    // ... for this game itself
    int l1_rank = -1;       // place in the L1 order (0 = first); -1 = not listed
    bool l1_rule = false;   // that order comes from a driver rule
    std::string l2;         // verified | partial | weak; empty = no dat vouches for it
    std::string l3;         // high | medium | fails; empty = nothing reported
    unsigned l3_ok = 0;     // runs that started
    unsigned l3_fails = 0;  // runs that did not
    std::string l3_scope;   // exact | rollup | game (this game's own runs, ResolveInput::tested)
    std::vector<std::string> l3_targets;  // the builds the runs were on, to show where it was tested
    bool l3_other_target = false;         // none of them is the build asked for
    bool available = false;       // the front end ships this core
    bool first_download = false;  // non-commercial license: first download only
};

// What the answer would be if the front end stopped at this layer.
struct LayerAnswer {
    Layer layer = Layer::L0;
    bool used = false;        // the layer was within max_layer and had something to say
    std::string core;         // the first core with the layers up to this one
    std::string confidence;   // high | medium | low | none
};

struct Resolution {
    std::string core;        // empty when no layer could name a core
    // high: the layers agree with solid evidence; medium: one solid or two weak pieces; low: one
    // weak piece (a default); none: nothing to go on.
    std::string confidence = "none";
    int points = 0;          // the evidence behind `confidence`, see resolve.cpp
    Layer decided_by = Layer::L0;  // the highest layer that changed the first core
    Message reason_msg;
    std::string reason;
    std::vector<Message> notes;
    std::string note;
    // The first core stays first (L2 never reorders), but its dat does not account for the archive
    // while this other core's dat does, completely: the confidence is one step lower and this core
    // is moved right behind the first one, the core to try when the first does not start. Empty
    // when there is no such disagreement, or when a real run backs the first core.
    std::string l2_prefers;
    std::vector<ResolvedCore> options;  // best first
    std::vector<LayerAnswer> layers;    // L0..L3, in order
};

Resolution resolve_core(const ResolveInput& input);

}  // namespace poniaident
