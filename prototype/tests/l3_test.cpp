// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
// L3: content keys, the results of real runs, and how they reorder the cores of an L2 answer.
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

const char* kHeader = "romset\thash_algo\thash\tcore\tok\tfails\ttarget\tcore_build\tlast_run\tsource\n";

// One results line: romset, algorithm, hash, core, ok runs, failed runs.
std::string line(const std::string& romset, const std::string& algo, const std::string& hash, const std::string& core,
                 int ok, int fails) {
    return romset + "\t" + algo + "\t" + hash + "\t" + core + "\t" + std::to_string(ok) + "\t" + std::to_string(fails) +
           "\tandroid-v8a\t\t2026-12-25\tbatch1\n";
}

std::size_t count_notes(const poniaident::Identification& id, const char* code) {
    std::size_t n = 0;
    for (const poniaident::Message& note : id.core_choice.notes) n += note.code == code;
    return n;
}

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

    // Verdicts come from the counts alone: one run counts, there is no threshold.
    check(l3_verdict_for(1, 0) == "high", "every run started: high");
    check(l3_verdict_for(3, 1) == "medium", "some started, some not: medium");
    check(l3_verdict_for(0, 2) == "fails", "none started: fails");

    // The results file: lines with the same key add up, whatever their target or batch.
    const std::string table = std::string("# real runs\n") + kHeader +
                              line("sf2ce", set_algo, "1111222233334444", "fbneo", 0, 2) +
                              line("sf2ce", set_algo, "1111222233334444", "fbneo", 0, 1) +
                              line("sf2ce", set_algo, "1111222233334444", "mame2003_plus", 2, 0) +
                              line("sf2ce", archive_algo, "1111222233334444", "mame2010", 1, 0) +
                              "broken\trow\n" +
                              line("bad", set_algo, "9999", "fbneo", 0, 0) +   // no run at all
                              "bad\t" + set_algo + "\t9999\tfbneo\tx\t1\tandroid-v8a\t\t\t\n";  // not a number
    L3Results results;
    check(results.load_text(table) == 4, "valid lines are read, the rest skipped");

    L3Verdict verdict;
    check(results.find("sf2ce", set_algo, "1111222233334444", "fbneo", verdict), "found");
    check(verdict.ok == 0 && verdict.fails == 3 && verdict.verdict == "fails" && verdict.scope == "exact",
          "two lines of one key add up");
    check(results.find("sf2ce", set_algo, "1111222233334444", "mame2003_plus", verdict) && verdict.verdict == "high",
          "every run started");
    check(!results.find("sf2ce", set_algo, "1111222233334444", "mame2010", verdict),
          "a line under another hash algorithm is a different content");
    check(!results.find("sf2ce", set_algo, "9999222233334444", "fbneo", verdict), "other content, no answer");
    check(!results.find("bad", set_algo, "9999", "fbneo", verdict), "a line without a valid run is skipped");

    // Columns are found by name: another order and extra columns read the same.
    {
        L3Results reordered;
        const std::string text = std::string("fails\tcore\textra\tromset\tok\thash\thash_algo\n") +
                                 "1\tfbneo\tzzz\tkof98\t3\t9999888877776666\t" + set_algo + "\n";
        check(reordered.load_text(text) == 1, "a reordered header is understood");
        check(reordered.find("kof98", set_algo, "9999888877776666", "fbneo", verdict) && verdict.ok == 3 &&
                  verdict.fails == 1 && verdict.verdict == "medium",
              "values come from the named columns");
        L3Results missing_column;
        check(missing_column.load_text("romset\thash_algo\thash\tcore\tok\na\tb\tc\td\t1\n") == 0,
              "a header without the fails column is refused as a whole");
        L3Results old_layout;
        check(old_layout.load_text("romset\tcrc_set_hash\thash_algo\tcore\tusers\tinstalls\tok_ratio\ttrusted\n"
                                   "a\tb\tc\td\t5\t5\t1.0\t1\n") == 0,
              "a file of the former aggregate layout is not a results file");
    }

    // Rollup: any version of a set on a core, built from the same lines, never better than medium.
    {
        L3Results rolled;
        rolled.load_text(std::string(kHeader) + line("sf2", set_algo, "aaaa", "fbneo", 4, 0) +
                         line("sf2", archive_algo, "bbbb", "fbneo", 2, 0) +
                         line("sf2", set_algo, "aaaa", "mame2003_plus", 0, 2));
        check(rolled.find_rollup("sf2", "fbneo", verdict) && verdict.ok == 6 && verdict.verdict == "medium" &&
                  verdict.scope == "rollup",
              "a rollup of only good runs is still only medium");
        check(rolled.find_rollup("sf2", "mame2003_plus", verdict) && verdict.verdict == "fails",
              "a failing rollup stays fails");

        // An answer whose content key has no exact line: the rollup decides, and reorders too.
        Identification newer;
        newer.path = "/roms/sf2.zip";
        newer.archive_hash = "1212121212121212";
        newer.candidates.push_back(certain_set("sf2", "abababababababab"));  // a key no exact line has
        newer.core_choice.core = "mame2003_plus";
        newer.core_choice.options = {option("mame2003_plus"), option("fbneo")};
        apply_l3(newer, rolled);
        const std::vector<CoreOption>& o = newer.core_choice.options;
        check(o[0].core == "fbneo" && o[0].l3_scope == "rollup" && o[0].l3_verdict == "medium",
              "the rollup answer comes first when it runs");
        check(o[1].core == "mame2003_plus" && o[1].l3_verdict == "fails" && o[1].l3_fails == 2,
              "a rollup fails moves the core last");
        check(count_notes(newer, "l3_fails_on_core_rollup") == 1, "the move says it comes from an older version");
        apply_l3(newer, rolled);
        check(count_notes(newer, "l3_fails_on_core_rollup") == 1 && newer.core_choice.options[0].core == "fbneo",
              "applying twice changes nothing the second time");
    }

    // Builds: asked for one, its own runs answer; runs on other builds only are flagged and never high.
    {
        const std::string header = "romset\thash_algo\thash\tcore\tok\tfails\ttarget\n";
        L3Results builds;
        builds.load_text(header + "k\t" + set_algo + "\th\tfbneo\t2\t0\tandroid-v8a\n" +
                         "k\t" + set_algo + "\th\tfbneo\t0\t1\twindows-x64\n" +
                         "k\t" + set_algo + "\th\tmame2010\t3\t0\tandroid-v8a\n" +
                         "k\t" + set_algo + "\th\tmame2003_plus\t1\t0\t\n");
        check(builds.find("k", set_algo, "h", "fbneo", verdict, "android-v8a") && verdict.verdict == "high" &&
                  verdict.targets == std::vector<std::string>({"android-v8a"}) && !verdict.other_target,
              "the build's own runs answer");
        check(builds.find("k", set_algo, "h", "fbneo", verdict, "windows-x64") && verdict.verdict == "fails" &&
                  verdict.fails == 1 && verdict.ok == 0,
              "another build of the same core can disagree");
        check(builds.find("k", set_algo, "h", "fbneo", verdict) && verdict.verdict == "medium" && verdict.ok == 2 &&
                  verdict.fails == 1 && verdict.targets.size() == 2 && !verdict.other_target,
              "asked for no build, every run counts");
        check(builds.find("k", set_algo, "h", "mame2010", verdict, "linux-arm64") && verdict.verdict == "medium" &&
                  verdict.other_target && verdict.targets == std::vector<std::string>({"android-v8a"}),
              "runs on other builds only: flagged, never high, and named");
        check(builds.find("k", set_algo, "h", "mame2003_plus", verdict, "linux-arm64") && verdict.verdict == "high" &&
                  !verdict.other_target && verdict.targets.empty(),
              "a line naming no build counts for every build");

        Identification on_windows;
        on_windows.candidates.push_back(certain_set("k", "h"));
        on_windows.core_choice.core = "fbneo";
        on_windows.core_choice.options = {option("fbneo"), option("mame2010")};
        apply_l3(on_windows, builds, "windows-x64");
        const std::vector<CoreOption>& w = on_windows.core_choice.options;
        check(w[0].core == "mame2010" && w[0].l3_verdict == "medium" && w[0].l3_other_target &&
                  w[0].l3_targets == std::vector<std::string>({"android-v8a"}),
              "on a build with its own failure, the core measured elsewhere goes first, marked");
        check(w[1].core == "fbneo" && w[1].l3_verdict == "fails" && !w[1].l3_other_target,
              "the build's own failure moves its core last");
    }

    // A core real runs prove goes first even when no core fails; the others keep their order.
    {
        L3Results proven;
        proven.load_text(std::string(kHeader) + line("stv1", set_algo, "h1", "mame2003_plus", 5, 0));
        Identification run;
        run.candidates.push_back(certain_set("stv1", "h1"));
        run.core_choice.core = "mamearcade";
        run.core_choice.options = {option("mamearcade"), option("fbneo"), option("mame2003_plus")};
        apply_l3(run, proven);
        const std::vector<CoreOption>& p = run.core_choice.options;
        check(p[0].core == "mame2003_plus" && p[0].l3_verdict == "high" && p[0].l3_ok == 5, "a proven core goes first");
        check(p[1].core == "mamearcade" && p[2].core == "fbneo", "the other cores keep their order");
        check(run.core_choice.core == "mame2003_plus", "the choice follows the proven core");
        check(count_notes(run, "l3_proven_on_core") == 1, "the move is explained");
        apply_l3(run, proven);
        check(count_notes(run, "l3_proven_on_core") == 1 && run.core_choice.options[0].core == "mame2003_plus",
              "applying twice changes nothing the second time");

        Identification already;
        already.candidates.push_back(certain_set("stv1", "h1"));
        already.core_choice.core = "mame2003_plus";
        already.core_choice.options = {option("mame2003_plus"), option("fbneo")};
        apply_l3(already, proven);
        check(already.core_choice.options[0].core == "mame2003_plus" && already.core_choice.notes.empty(),
              "a proven core that is already first adds no note");
    }

    // An L2 answer whose first core fails: it moves behind the one that runs.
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
    check(options[0].core == "mame2003_plus" && options[0].l3_verdict == "high" && options[0].l3_ok == 2,
          "the core that runs comes first, with its counts");
    check(options[1].core == "mame2010" && options[1].l3_verdict == "medium" && options[1].l3_scope == "rollup",
          "a core with runs on another version only is a rollup medium and keeps its place");
    check(options[2].core == "fbneo" && options[2].l3_verdict == "fails" && options[2].l3_fails == 3,
          "the failing core goes last");
    check(answer.core_choice.core == "mame2003_plus" && answer.core_choice.verified, "the choice follows the order");
    check(count_notes(answer, "l3_fails_on_core") == 1 && answer.core_choice.note.find("fbneo") != std::string::npos,
          "the move is explained");

    // Not a certain match: the archive's own content, still named after the identified set and
    // never after the user's file name.
    Identification loose = answer;
    loose.candidates[0].confidence = Confidence::probable;
    const L3Key archive_key = l3_key_for(loose);
    check(archive_key.romset == "sf2ce" && archive_key.hash_algo == archive_algo &&
              archive_key.hash == "abcdefabcdefabcd",
          "an uncertain match is keyed by what the archive holds, under the set name");

    // Never recorded: nothing identified, a bios, a name relation, or a name that is not a set name.
    {
        Identification none;
        none.path = "/roms/My Game.zip";
        none.archive_hash = "0000000000000000";
        check(l3_key_for(none).hash.empty() && l3_key_for(none).romset.empty(), "nothing identified, no key");

        Identification bios = loose;
        bios.candidates[0].bios = true;
        check(l3_key_for(bios).hash.empty(), "a bios is not recorded");

        Identification relation = loose;
        relation.candidates[0].relation_only = true;
        check(l3_key_for(relation).hash.empty(), "a name relation is not recorded");

        Identification odd = loose;
        odd.candidates[0].set = "Street Fighter";
        check(l3_key_for(odd).hash.empty(), "a set name outside a-z0-9_ is not recorded");

        Identification bare = loose;
        bare.archive_hash.clear();
        check(l3_key_for(bare).hash.empty(), "no counted file, no key");
    }

    // Nothing recorded for the key: the answer is left exactly as it was.
    Identification untouched;
    untouched.path = "x.zip";
    untouched.archive_hash = "0000000000000000";
    untouched.candidates.push_back(certain_set("x", "0123012301230123"));
    untouched.core_choice.core = "fbneo";
    untouched.core_choice.options = {option("fbneo"), option("mame2010")};
    apply_l3(untouched, results);
    check(untouched.core_choice.options[0].core == "fbneo" && untouched.core_choice.notes.empty(),
          "no run, no change");

    // Every offered core fails: there is nowhere better to go, so the order stays.
    L3Results all_fail;
    all_fail.load_text(std::string(kHeader) + line("t", set_algo, "h", "fbneo", 0, 5) +
                       line("t", set_algo, "h", "mame2010", 0, 5));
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
