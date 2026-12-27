#pragma once

#include "core/usage.h"

#include <expected>
#include <filesystem>

namespace aum {

// Accepts absolute paths on local drives only. O(length). Thread-safe.
[[nodiscard]] bool usablePath(const std::filesystem::path& path);

// Checks each component without following links. A missing source is distinct from an
// unsafe one. O(components). Thread-safe, but the result can be outdated on return.
[[nodiscard]] Status sourceStatus(const std::filesystem::path& file);

// Validates the open handle, not the name. Fails when the file is unsafe, unreadable,
// changing or larger than 4 MiB. O(size). Thread-safe.
[[nodiscard]] std::expected<std::string, Status> readCacheFile(const std::filesystem::path& file);

} // namespace aum
