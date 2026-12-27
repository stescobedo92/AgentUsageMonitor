#pragma once

#include "process/agents.h"

#include <algorithm>
#include <atomic>

namespace aum::test {
namespace fs = std::filesystem;

inline constexpr std::uint64_t now = 1'000'000;
inline constexpr std::uint64_t perSecond = 100;

struct Program {
    ProcessEntry entry;
    fs::path path;
    Access access = Access::granted;
};

// A table that the test controls. `lazy` behaves like Windows, whose list has no times.
class FixedTable final : public ProcessTable {
public:
    std::vector<Program> programs;
    bool lazy = false;
    int programReads = 0;
    int creationReads = 0;

    ProcessList list(const StopToken&) override {
        ProcessList result{{}, now, perSecond, true};
        for (const auto& program : programs) {
            result.entries.push_back(program.entry);
            if (lazy) result.entries.back().created = 0;
        }
        return result;
    }
    ProcessDetails details(const ProcessEntry& entry, const ProcessList&, Detail wanted) override {
        ++(wanted == Detail::program ? programReads : creationReads);
        const auto found = std::ranges::find(programs, entry.id, [](const Program& p) { return p.entry.id; });
        if (found == programs.end() || found->access == Access::gone) return {};
        if (found->access == Access::denied) return {Access::denied, 0, {}};
        return {Access::granted, found->entry.created, wanted == Detail::program ? found->path : fs::path{}};
    }
};

inline InstallFolders knownFolders() {
    InstallFolders folders;
#ifdef _WIN32
    folders.home = "C:/Profiles/dev";
    folders.localData = "C:/Profiles/dev/AppData/Local";
    folders.roamingData = "C:/Profiles/dev/AppData/Roaming";
    folders.programFiles = "C:/Program Files";
    folders.commands = {"C:/Windows/System32", "C:/Profiles/dev/AppData/Roaming/npm"};
#else
    folders.home = "/profiles/dev";
    folders.commands = {"/usr/bin", "/profiles/dev/.npm-global/bin"};
#endif
    folders.codexHome = folders.home / ".codex";
    return folders;
}

// Where the official installer puts Claude Code.
inline fs::path claudeProgram(const InstallFolders& folders = knownFolders()) {
#ifdef _WIN32
    return folders.home / ".local/bin/claude.exe";
#else
    return folders.home / ".local/share/claude/versions/2.1.0";
#endif
}

inline fs::path elsewhere(const std::string& name) {
#ifdef _WIN32
    return "C:/Temp/" + name + ".exe";
#else
    return "/tmp/" + name;
#endif
}

inline Program claude(std::uint32_t id, std::uint32_t parent, std::uint64_t created) {
    return {{id, parent, created, "claude"}, claudeProgram()};
}
inline Program other(std::uint32_t id, std::uint32_t parent, std::uint64_t created, const std::string& name = "tool") {
    return {{id, parent, created, name}, elsewhere(name)};
}

} // namespace aum::test
