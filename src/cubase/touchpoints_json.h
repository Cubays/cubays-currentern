// cubase.json of Currentern, written from the touchpoint table (touchpoints.cpp). Not part of the mod's dll: the self-test and
// the currentern-cubase-json tool link it. The table stays the one source; cubase.json beside mod.json is its MODS.md
// "Merge-ready internals" form, and the self-test fails when the two differ.
#pragma once

#include <string>

namespace currentern::cubase {

// The whole file, LF line endings, one entry per line, in table order. Throws std::runtime_error when the table is
// inconsistent (one name with two different values), which would make the file lie.
std::string touchpointsJson();

// Compares the file at `path` with touchpointsJson() (line endings ignored). Empty = they agree; else why not.
std::string compareCubaseJson(const char* path);

// Writes touchpointsJson() to `path` (LF). False when the file cannot be written.
bool writeCubaseJson(const char* path);

} // namespace currentern::cubase
