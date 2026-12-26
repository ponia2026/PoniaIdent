// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// The build targets the front end ships. A core built for one target does not always behave like
// the same core built for another, so real-run results (L3) are kept per target. The platform
// rules are the same on every target: whether a core is offered at all is the front end's to
// say (use_full_mame, ResolveInput::allow_full_mame), and how it fares there is what L3 measures.
// WindowsX64 is last so the earlier values keep their numbers.
enum class Target { LinuxX64, LinuxArm64, LinuxArm32, AndroidV8a, AndroidV7a, WindowsX64 };

// "linux-x86_64", "linux-arm64", "linux-armhf", "android-v8a", "android-v7a", "windows-x64".
const char* target_name(Target target);

// Accepts the names above plus a few spellings ("arm32", "v7a"). Returns false and leaves
// out untouched when the name is unknown.
bool parse_target(const std::string& name, Target& out);

// The target of the program being compiled, from the compiler's own platform macros: Android or
// not, then the CPU. A front end can use it as the default and still pass its own (a 32-bit build
// running on a 64-bit system, an unusual port). Platforms outside the list fall back to the
// closest one (an x86 Android build counts as android-v8a).
Target build_target();

// The core the front end would launch for a system on a target. Empty when the system has
// no core there. This mirrors the front end's published system table as data; the engine
// does not link against, or copy code from, the front end tree.
std::string default_core_for_system(const std::string& system, Target target);

// Does the front end ship (or first-download) a core with this id at all?
bool core_exists(const std::string& core);

// True when the core's license forbids putting it in the installer, so it can only be
// fetched on first use. That is a licensing fact about the core, not about the romset.
bool core_needs_first_download(const std::string& core);

// Turns the candidates for one archive into one answer to "which .so do I run".
// Rules, in order:
// 1. Only a candidate that actually matched files can name a core; a name alone cannot.
// 2. A candidate whose rom list the archive satisfies completely beats one that only
//    partly matched (completeness, not score, decides that).
// 3. Among equals, the core the front end uses by default for that hardware wins.
// 4. A result nobody validated is never given a core here; scan_folder fills in a
//    collection level fallback instead.
// Pads the ordered core list with blind fallbacks so a front end can try them in turn when the
// first choice fails to load. Order is: cores a dat vouched for (already in options), the
// collection's own core (the inferred answer, if any), then the arcade cores that can run
// romsets in general. The list stops at max_options; guesses are marked CoreOption::guess so
// nobody reads them as verified. Does nothing for an archive with no core context at all. Full
// MAME is among the general fallbacks only when use_full_mame is true.
void append_fallbacks(CoreChoice& choice, Target target, std::size_t max_options = 3, bool use_full_mame = true);

// With use_full_mame false (the default for the front end) the full MAME core never appears in
// the options: a romset only it can verify is answered with FBNeo as a blind first try.
CoreChoice choose_core(const std::vector<Candidate>& candidates, Target target,
                       bool use_full_mame = true);

}  // namespace poniaident
