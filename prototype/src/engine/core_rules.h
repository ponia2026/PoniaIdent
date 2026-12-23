// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>

#include "poniaident/types.h"

namespace poniaident {

struct CoreSuggestion {
    std::string system;  // hardware family, derived from the MAME driver file
    std::string core;    // libretro core the set was actually verified against
    Message message;     // why that core, translatable
    std::string reason;  // English text of message
};

// The core that a dat file belongs to, taken from its name: mame2010.xml -> "mame2010".
// The recommendation never guesses a core the set was not verified against, because a
// MAME romset and an FBNeo romset of the same game are not interchangeable.
std::string core_from_dat_path(const std::string& dat_path);

// The platform family a dat core belongs to: mame2010 / mame2003_plus / mamearcade -> "mame",
// fbneo -> "fbneo". This is the same grouping the front end's platform folders use, and it is
// what lets a scan be told "this folder is MAME" instead of letting load order decide.
std::string dat_family(const std::string& dat_core);

// Hardware family for a MAME sourcefile ("cps2.c" -> "cps2"). When the driver is not in
// the table the driver stem itself is returned, which is still a true statement.
// Empty only when no driver is known at all.
std::string system_from_driver(const std::string& sourcefile);

// driver: the driver file for this set, possibly supplied by another dat.
// driver_from: core name of the dat that supplied it, empty when it came from dat_core.
CoreSuggestion suggest_core(const std::string& driver, const std::string& driver_from,
                            const std::string& dat_core);

}  // namespace poniaident
