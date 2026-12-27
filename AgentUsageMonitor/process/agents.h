#pragma once

#include "process/locations.h"
#include "process/table.h"

#include <chrono>
#include <map>

namespace aum {

// How sure the app is that a program is the agent whose name it has.
enum class Confidence : std::uint8_t {
    unknown,   // Nothing but the name matches. Never show it as the agent.
    probable,  // The user's command starts it, or its folder looks like the agent's package
    confirmed, // It runs from a known install location of the agent
};

// Hook events set the other states in a later phase.
enum class RunState : std::uint8_t { running, waiting, finished, failed };

// One agent with the processes that it consists of.
struct AgentInstance {
    ProcessKey key; // The oldest process of the group
    std::uint32_t parent = 0;
    AgentId agent = AgentId::other;
    Confidence confidence = Confidence::unknown;
    RunState state = RunState::running;
    std::uint32_t processes = 1;
    std::chrono::seconds age{};
    bool ageKnown = false; // False without a readable start, or when the clock was set back since
    bool located = true;   // False when the system does not tell where the program is
};

struct RunningAgents {
    std::vector<AgentInstance> instances; // Sorted by key
    bool complete = true;
};

// Finds running agents. Remembers the location of each identified program while it runs.
// Paths are never returned. Use from one thread.
class AgentFinder {
public:
    AgentFinder(std::unique_ptr<ProcessTable> table, InstallFolders folders)
        : table_(std::move(table)), folders_(std::move(folders)) {}

    // O(programs + agents x log agents). Throws std::system_error when the system gives no
    // list and std::bad_alloc. Stays usable afterwards.
    [[nodiscard]] RunningAgents find(const StopToken& stop = {});

    // The closest ancestor of a program that is an identified agent. A hint for a name or an
    // icon. Never base a permission on it: a parent can end, and any program of the user can
    // start another one from an agent's folder. O(programs).
    struct Launcher {
        AgentId agent = AgentId::other;
        Confidence confidence = Confidence::unknown;
        ProcessKey key;
    };
    [[nodiscard]] std::optional<Launcher> launcherOf(std::uint32_t id, const StopToken& stop = {});

    static constexpr int longestChain = 32;

private:
    struct Match {
        std::optional<AgentId> agent;
        Confidence confidence = Confidence::unknown;
        bool located = true;
    };
    // By name and path, not by process. A program can replace itself and keep its identity.
    using Memory = std::map<std::pair<std::string, std::filesystem::path::string_type>, Match>;

    // Sets the creation time of the entry when the list did not have it.
    [[nodiscard]] Match identify(ProcessEntry& entry, const ProcessList& list, Memory& next);
    [[nodiscard]] Match classify(const std::string& name, const std::filesystem::path& program) const;

    std::unique_ptr<ProcessTable> table_;
    InstallFolders folders_;
    Memory known_;
};

// Resolves the folders, so it may block.
[[nodiscard]] AgentFinder localAgentFinder(const InstallFolders& folders);

struct AgentChanges {
    std::vector<AgentInstance> started;
    std::vector<AgentInstance> ended;
};
// Both lists must be sorted by key. O(before + after). Thread-safe.
[[nodiscard]] AgentChanges compare(const std::vector<AgentInstance>& before, const std::vector<AgentInstance>& after);

// Limits a table to the programs that one program started, for tests and pictures on a
// computer with real agents.
[[nodiscard]] std::unique_ptr<ProcessTable> onlyDescendants(std::unique_ptr<ProcessTable> table, std::uint32_t root);
// The program chosen by AUM_TEST_ROOT. The interface says so when it is in use. An invalid
// value stands for no program at all, so a mistake never shows real ones.
[[nodiscard]] std::optional<std::uint32_t> testRoot();

} // namespace aum
