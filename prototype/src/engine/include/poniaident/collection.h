// SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial
// Copyright (c) 2026 Ponia
#pragma once

// Whole-collection questions a front end asks when the user points it at a ROM root:
//   survey_collection  what kind of collection is this and how is each folder read (cheap, reads
//                      folder names and metadata only, no archive is opened);
//   plan_collection    for a Pegasus collection, what core each game should run and how sure we are.
// Both are plain functions over the layout helpers in layout.h and the Identifier in identify.h.

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "poniaident/identify.h"
#include "poniaident/layout.h"
#include "poniaident/types.h"

namespace poniaident {

struct FolderInfo {
    std::string name;  // first-level folder name as it is on disk
    FolderClass klass;
};

struct PegasusSurvey {
    std::size_t metadata_files = 0;
    std::size_t games = 0;
    std::size_t declared = 0;                     // games whose launch names a core
    std::map<std::string, std::size_t> by_core;   // normalized core id -> games
};

struct Survey {
    Layout layout = Layout::bare;
    std::vector<FolderInfo> folders;  // sorted by name
    PegasusSurvey pegasus;            // filled only for a Pegasus collection
};

// False (with `error`) when `root` is not a readable folder.
bool survey_collection(const std::string& root, Survey& out, std::string& error);

// How one game was answered.
enum class PlanHow {
    declared,     // taken from the collection's own declaration; no dat was read
    dat,          // identified against the answer pack / dats; `identification` is filled
    missing,      // the metadata names a file that is not on disk
    unsupported,  // not a zip (7z...), or unreadable: nothing was checked
};

const char* to_string(PlanHow value);

struct PlanEntry {
    std::string collection;
    std::string game;
    std::string path;           // relative to the root, '/' separated
    std::string declared_core;  // normalized core named by the launch line, may be empty
    PlanHow how = PlanHow::declared;
    std::string core;           // the core to try first: the declared one, or the dat's answer
    bool identified = false;
    Identification identification;  // meaningful only when identified
};

struct PlanSummary {
    std::size_t declared = 0;
    std::size_t dat = 0;
    std::size_t missing = 0;
    std::size_t unsupported = 0;
};

// Receives each game as soon as it is answered. Return false to stop.
using PlanSink = std::function<bool(const PlanEntry&)>;

// A game that declares the FBNeo family is taken at its word and no dat is read for it (a MAME
// list would only call an FBNeo romset incomplete). A MAME-family game, or one that declares
// nothing, is identified with `identifier`. Any other declared core is reported as declared.
// False (with `error`) when `root` is not a folder or holds no metadata.pegasus.txt.
bool plan_collection(const std::string& root, const Identifier& identifier, const PlanSink& sink,
                     PlanSummary& summary, std::string& error);

}  // namespace poniaident
