// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// Reads a MAME or FBNeo style xml dat (the machine generated "-listxml" layout).
// This is a purpose built scanner, not a general XML parser: it understands <game> and
// <machine> elements with <rom> children, ignores software lists, and rejects anything it
// does not recognise instead of guessing.
bool read_dat(const std::string& path, std::vector<SetDef>& out, std::string& err);

}  // namespace poniaident
