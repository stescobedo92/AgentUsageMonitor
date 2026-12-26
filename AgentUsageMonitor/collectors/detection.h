#pragma once

#include "core/agent.h"
#include "core/usage.h"

#include <filesystem>

namespace aum {

using Reader = Usage (*)(const std::filesystem::path&);

struct Agent {
    AgentId id;
    bool executableFound;
    std::string_view source;
    std::filesystem::path file;
    Reader reader;
};

// Explicit inputs keep detection independent of the caller's real profile in tests.
struct Locations {
    std::vector<std::filesystem::path> searchPath;
    std::filesystem::path codex;
    std::filesystem::path claude;
    std::filesystem::path openCode;
};

// Reads the environment. Unsafe or relative settings become empty paths.
// O(n^2) in PATH entries. Do not call while another thread changes the environment.
Locations localLocations();

// Checks file metadata only and never starts a program. An unreadable entry counts as
// absent. O(agents x directories). Thread-safe.
std::vector<Agent> detectAgents(const Locations& locations);

} // namespace aum
