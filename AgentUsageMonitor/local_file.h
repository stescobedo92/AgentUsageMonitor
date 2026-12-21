#pragma once

#include "usage.h"

#include <optional>

namespace aum {

// Use only absolute local paths. A missing source is distinct from an unsafe one.
bool usablePath(const std::filesystem::path& path);
Status sourceStatus(const std::filesystem::path& file);
std::optional<std::string> readCacheFile(const std::filesystem::path& file);

} // namespace aum
