#pragma once

#include "core/usage.h"

#include <filesystem>
#include <optional>

namespace aum {

// Accepts absolute paths on local drives only. O(length). Thread-safe.
bool usablePath(const std::filesystem::path& path);

// Checks each component without following links. A missing source is distinct from an
// unsafe one. O(components). Thread-safe, but the result can be outdated on return.
Status sourceStatus(const std::filesystem::path& file);

// Validates the open handle, not the name. Empty when the file is unsafe, unreadable,
// changing or larger than 4 MiB. O(size). Thread-safe.
std::optional<std::string> readCacheFile(const std::filesystem::path& file);

} // namespace aum
