#pragma once

#include "usage.h"

namespace aum {

// Explicit inputs keep detection independent of the caller's real profile in tests.
struct Locations {
    std::vector<std::filesystem::path> searchPath;
    std::filesystem::path codex;
    std::filesystem::path claude;
    std::filesystem::path openCode;
};

Locations localLocations();
std::vector<Agent> detectAgents(const Locations& locations);

} // namespace aum
