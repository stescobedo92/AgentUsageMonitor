#pragma once

#include "core/event.h"
#include "platform/worker.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aum {

// One running program as the system lists it. The app never reads a command line, a window
// title, an environment, the memory or the user of another program.
struct ProcessEntry {
    std::uint32_t id = 0;
    std::uint32_t parent = 0;
    std::uint64_t created = 0; // 0 when only details() can tell
    // File name, or the short name on Linux and macOS. A program can choose it freely.
    std::string name;
    bool operator==(const ProcessEntry&) const = default;
};

struct ProcessList {
    std::vector<ProcessEntry> entries;
    std::uint64_t taken = 0; // When the list was finished, in the units of `created`
    std::uint64_t unitsPerSecond = 1;
    bool complete = true; // False when there were too many programs
};

enum class Detail : std::uint8_t { creation, program };
enum class Access : std::uint8_t { granted, denied, gone };

// Tells whether a program took over the identifier of the listed one, for systems whose list
// has no creation times. A time after `now` only shows that the clock was set back.
[[nodiscard]] constexpr bool tookOver(std::uint64_t created, std::uint64_t listed, std::uint64_t now) noexcept {
    return created > listed && created <= now;
}

struct ProcessDetails {
    Access access = Access::gone;
    std::uint64_t created = 0;
    std::filesystem::path program; // Empty when not wanted, not known or not valid on this side of a container
};

// The running programs. Tests replace it with a fixed table.
class ProcessTable {
public:
    ProcessTable() = default;
    ProcessTable(const ProcessTable&) = delete;
    ProcessTable& operator=(const ProcessTable&) = delete;
    ProcessTable(ProcessTable&&) = delete;
    ProcessTable& operator=(ProcessTable&&) = delete;
    virtual ~ProcessTable() = default;

    // O(programs), at most `maximum` of them. A stop returns those found so far. Throws
    // std::system_error when the system gives no list.
    [[nodiscard]] virtual ProcessList list(const StopToken& stop) = 0;

    // Describes the same program that was listed, or reports it as gone when its identifier
    // now belongs to another one. Uses the least access that the system offers. O(1).
    [[nodiscard]] virtual ProcessDetails details(const ProcessEntry& entry, const ProcessList& list, Detail wanted) = 0;

    static constexpr std::size_t maximum = 50'000;
};

[[nodiscard]] std::unique_ptr<ProcessTable> systemProcesses();

// Reads one line of /proc/<id>/stat. Nothing for malformed text and for programs that have
// ended. Compiled everywhere, so that every platform tests it. O(length).
[[nodiscard]] std::optional<ProcessEntry> parseProcessStat(std::string_view text);

} // namespace aum
