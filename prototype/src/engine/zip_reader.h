// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>

#include "poniaident/types.h"

namespace poniaident {

// Reads the central directory of a zip archive. Entries are not decompressed: name,
// uncompressed size and crc32 are read straight from the central directory, which is all
// the matching in this milestone needs.
bool read_zip(const std::string& path, ZipArchive& out, std::string& err);

}  // namespace poniaident
