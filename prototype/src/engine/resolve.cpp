// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#include "poniaident/resolve.h"

#include <algorithm>
#include <cstddef>

namespace poniaident {
namespace {

// Whether the front end offers full MAME is its own to say; how well it runs on a build is L3's.
bool core_usable(const ResolveInput& in, const std::string& core) {
    if (core.empty()) return false;
    return !(core == "mamearcade" && !in.allow_full_mame);
}

bool layer_has_input(const ResolveInput& in, int layer) {
    switch (layer) {
        case 0: return in.declaration != nullptr;
        case 1: return in.platform != nullptr && in.platform->known;
        case 2: return in.identification != nullptr;
        default: return (in.l3 != nullptr && !in.l3->empty()) || !in.tested.empty();
    }
}

// This game's own runs of one core, read for a build the same way the results file is: the
// build's own runs (and runs naming no build) when there are any, otherwise all of them, flagged
// and never better than medium.
L3Verdict tested_verdict(const std::vector<TestedCore>& tested, const std::string& core, const std::string& target) {
    L3Verdict out;
    out.scope = "game";
    bool own = false;
    for (const TestedCore& run : tested) {
        if (run.core == core && (run.target == target || run.target.empty())) own = true;
    }
    for (const TestedCore& run : tested) {
        if (run.core != core) continue;
        if (own && !(run.target == target || run.target.empty())) continue;
        (run.ok ? out.ok : out.fails) += 1;
        if (!run.target.empty() && std::find(out.targets.begin(), out.targets.end(), run.target) == out.targets.end()) {
            out.targets.push_back(run.target);
        }
    }
    std::sort(out.targets.begin(), out.targets.end());
    out.other_target = !own;
    out.verdict = l3_verdict_for(out.ok, out.fails);
    if (out.other_target && out.verdict == "high") out.verdict = "medium";
    return out;
}

// The cores real runs may have reported on even when no other layer offered them.
const char* const kArcadeCores[] = {"mamearcade", "fbneo", "mame2003_plus", "mame2010"};

// Every core any layer up to `cap` offers, scored and ordered best first (see resolve.h).
std::vector<ResolvedCore> rank_cores(const ResolveInput& in, int cap, const L3Key& key, const std::string& romset) {
    std::vector<ResolvedCore> rows;
    // The returned pointer is good until the next call: rows may grow.
    auto get = [&](const std::string& core) -> ResolvedCore* {
        if (!core_usable(in, core)) return nullptr;
        for (ResolvedCore& row : rows) {
            if (row.core == core) return &row;
        }
        ResolvedCore row;
        row.core = core;
        row.available = core_exists(core);
        row.first_download = core_needs_first_download(core);
        rows.push_back(row);
        return &rows.back();
    };

    if (in.declaration) {
        const Declaration& declaration = *in.declaration;
        if (ResolvedCore* row = get(declaration.core)) {
            row->declared = true;
            row->pinned = declaration.source == "pegasus-game" || declaration.source == "gamelist" ||
                          declaration.source == "metadata-game";
            row->score += row->pinned ? 900 : 5;
        }
        for (std::size_t i = 0; i < declaration.candidates.size(); ++i) {
            if (ResolvedCore* row = get(declaration.candidates[i])) row->score += i == 0 ? 3 : 1;
        }
    }

    if (cap >= 1 && in.platform && in.platform->known) {
        // A driver rule says what a core can run, which a dat cannot tell (a core often starts a
        // romset its own dat does not describe): its first core stays ahead of another core's dat
        // match. Only real runs (L3) move it.
        static const int kRuleScore[4] = {300, 100, 50, 25};
        static const int kGeneralScore[4] = {4, 3, 2, 1};
        const std::vector<std::string>& cores = in.platform->cores;
        for (std::size_t i = 0; i < cores.size(); ++i) {
            ResolvedCore* row = get(cores[i]);
            if (!row) continue;
            const std::size_t slot = i < 4 ? i : 3;
            row->l1_rank = static_cast<int>(i);
            row->l1_rule = in.platform->core_rule;
            row->score += in.platform->core_rule ? kRuleScore[slot] : kGeneralScore[slot];
        }
    }

    // L2 says whether the files are right for a core's dat, not whether that core starts them: a
    // core often runs romsets its dat does not describe (translations, hacks, other dat versions)
    // and fails on boards its dat lists in full. So it adds no score; it is recorded, it raises
    // the confidence of the core that is first anyway, and it decides between cores that are
    // otherwise level.
    if (cap >= 2 && in.identification) {
        for (const CoreOption& option : in.identification->core_choice.options) {
            ResolvedCore* row = get(option.core);
            if (!row || option.guess) continue;  // a blind fallback is an offer, not evidence
            if (option.verified) row->l2 = "verified";
            else if (option.completeness >= 0.6) row->l2 = "partial";
            else row->l2 = "weak";
        }
    }

    if (cap >= 3) {
        const std::string target = target_name(in.target);
        auto record = [](ResolvedCore& row, const L3Verdict& verdict) {
            // Runs of another content version, or on another build only, weigh like a hint.
            const bool hint = verdict.scope == "rollup" || verdict.other_target;
            row.l3 = verdict.verdict;
            row.l3_ok = verdict.ok;
            row.l3_fails = verdict.fails;
            row.l3_scope = verdict.scope;
            row.l3_targets = verdict.targets;
            row.l3_other_target = verdict.other_target;
            if (verdict.verdict == "high") row.score += 1000;
            else if (verdict.verdict == "medium") row.score += hint ? 150 : 300;
            else if (verdict.verdict == "fails") row.score -= hint ? 500 : 1500;
        };

        // This game's own runs (the metadata's x-core-tested) are the most specific evidence: for
        // a core they cover, the results file is not read.
        std::vector<std::string> tested_cores;
        for (const TestedCore& run : in.tested) {
            if (!run.core.empty() && std::find(tested_cores.begin(), tested_cores.end(), run.core) == tested_cores.end()) {
                tested_cores.push_back(run.core);
            }
        }
        for (const std::string& core : tested_cores) {
            if (ResolvedCore* row = get(core)) record(*row, tested_verdict(in.tested, core, target));
        }

        if (in.l3 && !in.l3->empty()) {
            std::vector<std::string> universe;
            for (const ResolvedCore& row : rows) universe.push_back(row.core);
            for (const char* core : kArcadeCores) {
                if (std::find(universe.begin(), universe.end(), core) == universe.end()) universe.push_back(core);
            }
            for (const std::string& core : universe) {
                if (std::find(tested_cores.begin(), tested_cores.end(), core) != tested_cores.end()) continue;
                L3Verdict verdict;
                bool found =
                    !key.hash.empty() && in.l3->find(key.romset, key.hash_algo, key.hash, core, verdict, target);
                if (!found && !romset.empty()) found = in.l3->find_rollup(romset, core, verdict, target);
                if (!found) continue;
                if (ResolvedCore* row = get(core)) record(*row, verdict);
            }
        }
    }

    // Best total first; between equal totals the better dat match, then the order the layers first
    // offered the cores in (the sort is stable).
    auto l2_rank = [](const ResolvedCore& row) {
        if (row.l2 == "verified") return 2;
        return row.l2 == "partial" ? 1 : 0;
    };
    std::stable_sort(rows.begin(), rows.end(), [&l2_rank](const ResolvedCore& a, const ResolvedCore& b) {
        if (a.score != b.score) return a.score > b.score;
        return l2_rank(a) > l2_rank(b);
    });
    return rows;
}

// What the layers that back the first core are worth together. A default on its own is weak, a
// dat match or a real run is solid, and two layers that agree add up.
int evidence_points(const ResolvedCore& row) {
    int points = 0;
    if (row.pinned) points += 3;
    else if (row.declared) points += 2;
    if (row.l1_rank == 0) points += row.l1_rule ? 2 : 1;
    if (row.l2 == "verified") points += 3;
    else if (row.l2 == "partial") points += 1;
    if (row.l3 == "high") points += 5;
    else if (row.l3 == "medium") points += (row.l3_scope == "rollup" || row.l3_other_target) ? 1 : 3;
    return points;
}

const char* confidence_for(const ResolvedCore& row) {
    const int points = evidence_points(row);
    if (row.l3 == "fails") return points > 0 ? "low" : "none";  // every offered core fails
    if (points >= 5) return "high";
    if (points >= 3) return "medium";
    return points >= 1 ? "low" : "none";
}

}  // namespace

const char* layer_name(Layer layer) {
    switch (layer) {
        case Layer::L0: return "L0";
        case Layer::L1: return "L1";
        case Layer::L2: return "L2";
        case Layer::L3: return "L3";
    }
    return "L0";
}

Resolution resolve_core(const ResolveInput& in) {
    Resolution out;
    L3Key key;
    if (in.identification) key = l3_key_for(*in.identification);
    const std::string romset = key.romset.empty() ? romset_name(in.path) : key.romset;
    const int top = static_cast<int>(in.max_layer);

    // The answer at every depth: what a front end that stops at this layer would get. The layer
    // that decided the final core is the last one that changed the first core.
    out.layers.resize(4);
    std::string previous;
    int decided = 0;
    std::vector<ResolvedCore> final_rows;
    for (int layer = 0; layer <= 3; ++layer) {
        LayerAnswer& answer = out.layers[layer];
        answer.layer = static_cast<Layer>(layer);
        answer.used = layer <= top && layer_has_input(in, layer);
        answer.confidence = "none";
        if (layer > top) continue;
        std::vector<ResolvedCore> rows = rank_cores(in, layer, key, romset);
        if (!rows.empty()) {
            answer.core = rows.front().core;
            answer.confidence = confidence_for(rows.front());
            if (answer.core != previous) {
                decided = layer;
                previous = answer.core;
            }
        }
        if (layer == top) final_rows = std::move(rows);
    }
    out.decided_by = static_cast<Layer>(decided);
    out.options = std::move(final_rows);
    if (out.options.empty()) {
        out.reason_msg = make_message("resolve_none", {});
        out.reason = render_english(out.reason_msg);
        return out;
    }

    // L2 disagrees with the first core: another core's dat accounts for the archive completely and
    // the first one's does not. The order of the first core stands; the other one moves up to second
    // place and the answer is less sure.
    if (top >= 2 && out.options.front().l2 != "verified" && out.options.front().l3.empty()) {
        for (std::size_t k = 1; k < out.options.size(); ++k) {
            const ResolvedCore& other = out.options[k];
            if (other.l2 != "verified" || other.l3 == "fails" || !core_usable(in, other.core)) continue;
            out.l2_prefers = other.core;
            if (k > 1) {
                ResolvedCore moved = other;
                out.options.erase(out.options.begin() + static_cast<std::ptrdiff_t>(k));
                out.options.insert(out.options.begin() + 1, std::move(moved));
            }
            break;
        }
    }

    const ResolvedCore& first = out.options.front();
    out.core = first.core;
    out.points = evidence_points(first);
    out.confidence = confidence_for(first);
    if (!out.l2_prefers.empty()) {
        if (out.confidence == std::string("high")) out.confidence = "medium";
        else if (out.confidence == std::string("medium")) out.confidence = "low";
    }

    // The reason is the layer that put this core first, not every layer that agrees with it.
    if (first.l3 == "high" && out.decided_by == Layer::L3) {
        out.reason_msg = make_message("resolve_proven", {first.core, std::to_string(first.l3_ok)});
    } else if (first.l2 == "verified" && out.decided_by == Layer::L2) {
        out.reason_msg = make_message("resolve_verified", {first.core});
    } else if (first.pinned) {
        out.reason_msg = make_message("resolve_pinned", {first.core});
    } else if (first.l1_rank == 0 && first.l1_rule && in.platform) {
        out.reason_msg = make_message("resolve_rule", {first.core, in.platform->platform});
    } else if (first.declared) {
        out.reason_msg = make_message("resolve_declared", {first.core});
    } else if (first.l1_rank == 0 && in.platform) {
        out.reason_msg = make_message("resolve_default", {first.core, in.platform->bucket});
    } else {
        out.reason_msg = make_message("resolve_none", {});
    }
    out.reason = render_english(out.reason_msg);

    // A declared core that did not stay first: say who replaced it, so the front end can show it.
    if (in.declaration && !in.declaration->core.empty() && in.declaration->core != first.core) {
        if (core_usable(in, in.declaration->core)) {
            out.notes.push_back(make_message("resolve_replaces_declared",
                                             {first.core, in.declaration->core, layer_name(out.decided_by)}));
        } else {
            out.notes.push_back(make_message("resolve_core_unavailable", {in.declaration->core}));
        }
    }
    if (!out.l2_prefers.empty()) {
        out.notes.push_back(make_message("resolve_l2_prefers", {out.l2_prefers, first.core}));
    }
    for (const ResolvedCore& row : out.options) {
        if (row.l3 != "fails") continue;
        out.notes.push_back(make_message(row.l3_scope == "rollup" ? "l3_fails_on_core_rollup" : "l3_fails_on_core",
                                         {row.core, std::to_string(row.l3_fails)}));
    }
    out.note = render_english(out.notes);
    return out;
}

}  // namespace poniaident
