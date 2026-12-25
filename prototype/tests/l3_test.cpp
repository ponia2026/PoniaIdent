// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// L3: content keys, the published aggregate, and how it reorders the cores of an L2 answer.
#include <cstdio>
#include <string>
#include <vector>

#include "poniaident/l3.h"
#include "poniaident/messages.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

poniaident::CoreOption option(const char* core) {
    poniaident::CoreOption o;
    o.core = core;
    o.verified = true;
    return o;
}

poniaident::Candidate certain_set(const char* set, const char* hash) {
    poniaident::Candidate c;
    c.set = set;
    c.confidence = poniaident::Confidence::certain;
    c.crc_set_hash = hash;
    c.matched = 10;
    return c;
}

const char* kHeader =
    "romset\tcrc_set_hash\thash_algo\tcore\tcore_hash\tverdict\tusers\tinstalls\tok_ratio\tfirst_seen\tlast_seen\tschema\n";

}  // namespace

int main() {
    using namespace poniaident;
    const std::string set_algo = kSetHashAlgo;
    const std::string archive_algo = kArchiveHashAlgo;

    // FIPS 180-2 test vectors.
    check(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 of nothing");
    check(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 of abc");
    check(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
          "sha256 across two blocks");

    // The key text is sorted lowercase 8-digit hex with no separator.
    check(crc_list_hash({0x00000001, 0xdeadbeef}) == sha256_hex("00000001deadbeef").substr(0, 16), "hash recipe");
    check(crc_list_hash({0xdeadbeef, 0x00000001}) == crc_list_hash({0x00000001, 0xdeadbeef}), "order does not matter");
    check(crc_list_hash({1, 1, 2}) != crc_list_hash({1, 2}), "a repeated file is part of the content");
    check(crc_list_hash({1}).size() == 16, "16 hex digits");

    // What counts in the archive key: roms yes; folders, empty files and text side files no.
    check(counts_in_archive_hash("sf2_23.8f", 524288), "a rom counts");
    check(counts_in_archive_hash("roms/game.bin", 10), "a rom in a folder counts");
    check(!counts_in_archive_hash("roms/", 0), "a folder entry does not count");
    check(!counts_in_archive_hash("empty.bin", 0), "an empty file does not count");
    for (const char* side : {"readme.txt", "info.NFO", "notes.md", "x.dat", "x.xml", "x.json", "x.ini", "Game.CFG"}) {
        check(!counts_in_archive_hash(side, 100), side);
    }
    check(counts_in_archive_hash("cfg.d/rom", 10), "a dot in a folder name is not an extension");

    check(l3_verdict_for(0.95) == "high" && l3_verdict_for(0.90) == "high", "high threshold");
    check(l3_verdict_for(0.5) == "medium" && l3_verdict_for(0.89) == "medium", "medium band");
    check(l3_verdict_for(0.49) == "fails", "fails below one half");

    // Published file. fbneo has two binaries for one content: the same person can be behind
    // both, so users take the larger line instead of adding up.
    const std::string table =
        std::string("# l3 results\n") + kHeader +
        "sf2ce\t1111222233334444\t" + set_algo + "\tfbneo\taaaaaaaaaaaaaaaa\tfails\t6\t7\t0.1000\ta\tb\tponiaident.l3/1\n"
        "sf2ce\t1111222233334444\t" + set_algo + "\tfbneo\tbbbbbbbbbbbbbbbb\tfails\t4\t4\t0.3500\ta\tb\tponiaident.l3/1\n"
        "sf2ce\t1111222233334444\t" + set_algo + "\tmame2003_plus\taaaaaaaaaaaaaaaa\thigh\t8\t9\t1.0000\ta\tb\tponiaident.l3/1\n"
        "sf2ce\t1111222233334444\t" + archive_algo + "\tmame2010\tcccccccccccccccc\thigh\t9\t9\t1.0\tx\ty\tz\n"
        "untrusted\t5555666677778888\t" + set_algo + "\tfbneo\t\tmedium\t5\t5\t1.0\tx\ty\tz\n"
        "broken\trow\n"
        "bad\t1111222233334444\t" + set_algo + "\tfbneo\tx\tfails\t0\t3\t0.5\tx\ty\tz\n"
        "bad\t1111222233334444\t" + set_algo + "\tfbneo\tx\tfails\t3\t3\t1.5\tx\ty\tz\n";
    L3Results results;
    check(results.load_text(table) == 5, "valid rows are read, the rest skipped");

    L3Verdict verdict;
    check(results.find("sf2ce", set_algo, "1111222233334444", "fbneo", verdict), "found");
    check(verdict.users == 6, "users of two binaries take the larger line, never the sum");
    check(verdict.installs == 7, "installs of two binaries take the larger line too");
    check(verdict.scope == "exact", "an exact line says so");
    check(verdict.ok_ratio > 0.199 && verdict.ok_ratio < 0.201, "ok ratio weighted by users");
    check(verdict.verdict == "fails", "combined verdict");
    check(!results.find("sf2ce", set_algo, "1111222233334444", "mame2010", verdict),
          "a row under another hash algorithm is a different content");
    check(!results.find("sf2ce", set_algo, "9999222233334444", "fbneo", verdict), "other content, no answer");
    check(results.find("untrusted", set_algo, "5555666677778888", "fbneo", verdict) && verdict.verdict == "medium",
          "a source that could not read its core is never high");

    // Columns are found by name: another order and an extra column read the same.
    {
        L3Results reordered;
        const std::string text =
            "ok_ratio\tcore\tromset\tusers\tinstalls\tcrc_set_hash\textra\thash_algo\tcore_hash\n"
            "0.95\tfbneo\tkof98\t4\t5\t9999888877776666\tzzz\t" + set_algo + "\tdddddddddddddddd\n";
        check(reordered.load_text(text) == 1, "a reordered header is understood");
        check(reordered.find("kof98", set_algo, "9999888877776666", "fbneo", verdict) && verdict.users == 4 &&
                  verdict.installs == 5 && verdict.verdict == "high",
              "values come from the named columns");
        L3Results missing_column;
        check(missing_column.load_text("romset\tcrc_set_hash\thash_algo\tcore\tcore_hash\tinstalls\tok_ratio\n"
                                       "a\tb\tc\td\te\t5\t1.0\n") == 0,
              "a header without the users column is refused as a whole");
        L3Results no_trust;
        check(no_trust.load_text("romset\tcrc_set_hash\thash_algo\tcore\tusers\tinstalls\tok_ratio\n"
                                 "a\tb\tc\td\t5\t5\t1.0\n") == 0,
              "a header with neither trusted nor core_hash is refused: trust cannot be told");
    }

    // The current layout: the core binary is out of the key; builds and trusted say what is behind it.
    {
        L3Results current;
        const std::string text =
            "romset\tcrc_set_hash\thash_algo\tcore\tverdict\tusers\tinstalls\tok_ratio\tbuilds\ttrusted\n"
            "sf2\t1234123412341234\t" + set_algo + "\tfbneo\thigh\t4\t4\t1.0\t2\t1\n"
            "sf2\t1234123412341234\t" + set_algo + "\tmame2010\thigh\t3\t3\t1.0\t0\t0\n";
        check(current.load_text(text) == 2, "the current layout is read");
        check(current.find("sf2", set_algo, "1234123412341234", "fbneo", verdict) && verdict.verdict == "high" &&
                  verdict.users == 4,
              "a trusted line can be high");
        check(current.find("sf2", set_algo, "1234123412341234", "mame2010", verdict) && verdict.verdict == "medium",
              "trusted 0 holds a line at medium even with a perfect ratio");
    }

    // Rollup: any version of a set on a core. Never better than medium, and the two files cannot be
    // loaded the wrong way round.
    {
        const std::string rollup_text =
            std::string("# rollup\n") +
            "romset\tcore\tverdict\tusers\tinstalls\tok_ratio\tcontents\tbuilds\ttrusted\n"
            "sf2\tfbneo\tmedium\t9\t9\t1.0\t3\t2\t1\n"
            "sf2\tmame2003_plus\tfails\t5\t6\t0.1\t2\t1\t1\n";
        L3Results rolled;
        check(rolled.load_rollup_text(rollup_text) == 2 && rolled.rollup_size() == 2 && rolled.size() == 0,
              "a rollup file is read as rollup");
        check(rolled.find_rollup("sf2", "fbneo", verdict) && verdict.verdict == "medium" && verdict.scope == "rollup",
              "a perfect rollup line is still only medium");
        check(rolled.find_rollup("sf2", "mame2003_plus", verdict) && verdict.verdict == "fails" &&
                  verdict.installs == 6,
              "a failing rollup line stays fails");
        L3Results wrong_way;
        check(wrong_way.load_rollup_text(table) == 0, "an exact file is not taken for a rollup");
        check(wrong_way.load_text(rollup_text) == 0, "a rollup file is not taken for exact results");

        // An answer whose content key has no exact line: the rollup decides, and reorders too.
        L3Results both = rolled;
        both.load_text(table);
        Identification newer;
        newer.path = "/roms/sf2.zip";
        newer.archive_hash = "1212121212121212";
        newer.candidates.push_back(certain_set("sf2", "abababababababab"));  // a key no exact line has
        newer.core_choice.core = "mame2003_plus";
        newer.core_choice.options = {option("mame2003_plus"), option("fbneo")};
        apply_l3(newer, both);
        const std::vector<CoreOption>& o = newer.core_choice.options;
        check(o[0].core == "fbneo" && o[0].l3_scope == "rollup" && o[0].l3_verdict == "medium",
              "the rollup answer comes first when it runs");
        check(o[1].core == "mame2003_plus" && o[1].l3_verdict == "fails" && o[1].l3_scope == "rollup",
              "a rollup fails moves the core last");
        std::size_t rollup_notes = 0;
        for (const Message& note : newer.core_choice.notes) rollup_notes += note.code == "l3_fails_on_core_rollup";
        check(rollup_notes == 1, "the move says it comes from an older version of the set");
        apply_l3(newer, both);
        rollup_notes = 0;
        for (const Message& note : newer.core_choice.notes) rollup_notes += note.code == "l3_fails_on_core_rollup";
        check(rollup_notes == 1 && newer.core_choice.options[0].core == "fbneo",
              "applying twice changes nothing the second time");
    }

    // A core real runs prove goes first even when no core fails; the others keep their order.
    {
        L3Results proven;
        proven.load_text(std::string(kHeader) +
                         "stv1\th1\t" + set_algo + "\tmame2003_plus\tx\thigh\t5\t5\t1.0\ta\tb\tc\n");
        Identification run;
        run.candidates.push_back(certain_set("stv1", "h1"));
        run.core_choice.core = "mamearcade";
        run.core_choice.options = {option("mamearcade"), option("fbneo"), option("mame2003_plus")};
        apply_l3(run, proven);
        const std::vector<CoreOption>& p = run.core_choice.options;
        check(p[0].core == "mame2003_plus" && p[0].l3_verdict == "high", "a proven core goes first");
        check(p[1].core == "mamearcade" && p[2].core == "fbneo", "the other cores keep their order");
        check(run.core_choice.core == "mame2003_plus", "the choice follows the proven core");
        std::size_t proven_notes = 0;
        for (const Message& note : run.core_choice.notes) proven_notes += note.code == "l3_proven_on_core";
        check(proven_notes == 1, "the move is explained");
        apply_l3(run, proven);
        proven_notes = 0;
        for (const Message& note : run.core_choice.notes) proven_notes += note.code == "l3_proven_on_core";
        check(proven_notes == 1 && run.core_choice.options[0].core == "mame2003_plus",
              "applying twice changes nothing the second time");

        // A proven core that is already first changes nothing.
        Identification already;
        already.candidates.push_back(certain_set("stv1", "h1"));
        already.core_choice.core = "mame2003_plus";
        already.core_choice.options = {option("mame2003_plus"), option("fbneo")};
        apply_l3(already, proven);
        check(already.core_choice.options[0].core == "mame2003_plus" && already.core_choice.notes.empty(),
              "a proven core that is already first adds no note");
    }

    // An L2 answer whose first core is reported to fail: it moves behind the one that runs.
    Identification answer;
    answer.path = "/roms/Street Fighter II.zip";
    answer.archive_hash = "abcdefabcdefabcd";
    answer.candidates.push_back(certain_set("sf2ce", "1111222233334444"));
    answer.core_choice.core = "fbneo";
    answer.core_choice.options = {option("fbneo"), option("mame2003_plus"), option("mame2010")};
    answer.core_choice.options[2].verified = false;

    const L3Key key = l3_key_for(answer);
    check(key.romset == "sf2ce" && key.hash_algo == set_algo && key.hash == "1111222233334444",
          "a certain match is keyed by the dat's set");

    apply_l3(answer, results);
    const std::vector<CoreOption>& options = answer.core_choice.options;
    check(options.size() == 3, "no option is dropped");
    check(options[0].core == "mame2003_plus" && options[0].l3_verdict == "high" && options[0].l3_users == 8,
          "the core that runs comes first, with its verdict");
    check(options[1].core == "mame2010" && options[1].l3_verdict.empty(), "an unreported core keeps its place");
    check(options[2].core == "fbneo" && options[2].l3_verdict == "fails" && options[2].l3_users == 6,
          "the failing core goes last");
    check(answer.core_choice.core == "mame2003_plus" && answer.core_choice.verified, "the choice follows the order");
    bool noted = false;
    for (const Message& note : answer.core_choice.notes) noted = noted || note.code == "l3_fails_on_core";
    check(noted && answer.core_choice.note.find("fbneo") != std::string::npos, "the move is explained");

    // Not a certain match: the archive's own content, still named after the identified set and
    // never after the user's file name.
    Identification loose = answer;
    loose.candidates[0].confidence = Confidence::probable;
    const L3Key archive_key = l3_key_for(loose);
    check(archive_key.romset == "sf2ce" && archive_key.hash_algo == archive_algo &&
              archive_key.hash == "abcdefabcdefabcd",
          "an uncertain match is keyed by what the archive holds, under the set name");

    // Never a sample: nothing identified, a bios, a name relation, or a name that is not a set name.
    {
        Identification none;
        none.path = "/roms/My Game.zip";
        none.archive_hash = "0000000000000000";
        check(l3_key_for(none).hash.empty() && l3_key_for(none).romset.empty(), "nothing identified, no key");

        Identification bios = loose;
        bios.candidates[0].bios = true;
        check(l3_key_for(bios).hash.empty(), "a bios is not a sample");

        Identification relation = loose;
        relation.candidates[0].relation_only = true;
        check(l3_key_for(relation).hash.empty(), "a name relation is not a sample");

        Identification odd = loose;
        odd.candidates[0].set = "Street Fighter";
        check(l3_key_for(odd).hash.empty(), "a set name outside a-z0-9_ is not reported");

        Identification bare = loose;
        bare.archive_hash.clear();
        check(l3_key_for(bare).hash.empty(), "no counted file, no key");
    }

    // Nothing reported for the key: the answer is left exactly as it was.
    Identification untouched;
    untouched.path = "x.zip";
    untouched.archive_hash = "0000000000000000";
    untouched.candidates.push_back(certain_set("x", "0123012301230123"));
    untouched.core_choice.core = "fbneo";
    untouched.core_choice.options = {option("fbneo"), option("mame2010")};
    apply_l3(untouched, results);
    check(untouched.core_choice.options[0].core == "fbneo" && untouched.core_choice.notes.empty(),
          "no report, no change");

    // Every offered core fails: there is nowhere better to go, so the order stays.
    L3Results all_fail;
    all_fail.load_text(std::string(kHeader) +
                       "t\th\t" + set_algo + "\tfbneo\tx\tfails\t5\t5\t0.0\ta\tb\tc\n"
                       "t\th\t" + set_algo + "\tmame2010\tx\tfails\t5\t5\t0.1\ta\tb\tc\n");
    Identification doomed;
    doomed.candidates.push_back(certain_set("t", "h"));
    doomed.core_choice.core = "fbneo";
    doomed.core_choice.options = {option("fbneo"), option("mame2010")};
    apply_l3(doomed, all_fail);
    check(doomed.core_choice.options[0].core == "fbneo" && doomed.core_choice.options[0].l3_verdict == "fails",
          "all failing: order kept, verdicts still shown");

    if (failures == 0) std::printf("l3_test: ok\n");
    return failures == 0 ? 0 : 1;
}
