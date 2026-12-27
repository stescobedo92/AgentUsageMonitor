#pragma once

#include "core/agent.h"
#include "core/usage.h"
#include "platform/local_file.h"
#include "platform/worker.h"

#include <array>
#include <filesystem>
#include <optional>
#include <vector>

namespace aum {

// Shows whether a source changed since it was last read.
struct SourceState {
    // The file itself and, for a database, its log and its journal.
    std::array<FileState, 3> files{};
    // Change counters that a database keeps inside its files.
    std::array<std::byte, 64> counters{};
    bool operator==(const SourceState&) const = default;
};

using Reader = Usage (*)(const std::filesystem::path&, const StopToken&);
using StateReader = std::optional<SourceState> (*)(const std::filesystem::path&);

struct Agent {
    AgentId id;
    bool executableFound;
    std::string_view source;
    std::filesystem::path file;
    Reader reader;
    StateReader state = nullptr;
};

// Explicit inputs keep detection independent of the caller's real profile in tests.
struct Locations {
    std::vector<std::filesystem::path> searchPath;
    std::filesystem::path codex;
    std::filesystem::path claude;
    std::filesystem::path openCode;
};

// Finds the commands of the agents in the search path. Remembers what each folder lacks, so
// an unchanged folder costs one metadata call. Use from one thread.
class CommandSearch {
public:
    using Found = std::array<bool, agentCatalog.size()>;
    // The index of the result is the numeric agent identifier. A stop returns what was found
    // so far. O(folders), or O(folders x agents) the first time.
    [[nodiscard]] Found find(const std::vector<std::filesystem::path>& folders, const StopToken& stop);

private:
    struct Folder {
        FileState state;
        std::array<bool, agentCatalog.size()> absent{};
    };
    std::vector<Folder> folders_;
};

// Reads the environment. Unsafe or relative settings become empty paths.
// O(n log n) in PATH entries. Do not call while another thread changes the environment.
[[nodiscard]] Locations localLocations();

// Checks file metadata only and never starts a program. An unreadable entry counts as
// absent. A stop returns the agents found so far. O(agents x directories). Thread-safe.
[[nodiscard]] std::vector<Agent> detectAgents(const Locations& locations, CommandSearch& commands,
                                              const StopToken& stop = {});
[[nodiscard]] std::vector<Agent> detectAgents(const Locations& locations, const StopToken& stop = {});

// The files that hold the counters, also when they do not exist. O(1).
[[nodiscard]] std::vector<std::filesystem::path> sourceFiles(const Locations& locations);

} // namespace aum
