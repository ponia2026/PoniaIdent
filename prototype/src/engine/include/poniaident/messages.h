// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

#include <string>
#include <vector>

#include "poniaident/types.h"

namespace poniaident {

// Every sentence the engine says to a person is a Message: a stable code plus the values that
// belong in it. A front end translates by code and fills in the arguments; render_english()
// is the fallback text the command line prints and the JSON carries next to the code.
Message make_message(const std::string& code, std::vector<std::string> args = {});

// English text for a message; an unknown code renders as the code itself plus its arguments.
std::string render_english(const Message& message);

// "first; second" for a list of messages.
std::string render_english(const std::vector<Message>& messages);

}  // namespace poniaident
