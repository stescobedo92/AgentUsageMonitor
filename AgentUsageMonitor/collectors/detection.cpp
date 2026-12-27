#include "collectors/readers.h"
#include "platform/environment.h"
#include "platform/local_file.h"

#include <algorithm>
#include <array>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace aum {
namespace {
namespace fs = std::filesystem;

struct Source {
    AgentId id;
    std::string_view label;
    const char* name;
    fs::path Locations::*folder;
    Reader reader;
    StateReader state;
};
constexpr std::array sources{
    Source{AgentId::codex, "state_5.sqlite · per thread", "state_5.sqlite", &Locations::codex, readCodex, databaseState},
    Source{AgentId::claude, "stats-cache.json · per model", "stats-cache.json", &Locations::claude, readClaude, cacheState},
    Source{AgentId::openCode, "opencode.db · per session", "opencode.db", &Locations::openCode, readOpenCode, databaseState},
};

// An absent name can only appear by changing the folder. Anything else can change by itself,
// such as the permissions of a file or the target of a link.
enum class Command : std::uint8_t { absent, unusable, found };

Command probe(const fs::path& file) {
    std::error_code error;
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(file.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return GetLastError() == ERROR_FILE_NOT_FOUND ? Command::absent : Command::unusable;
    }
    constexpr DWORD special = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT;
    return !(attributes & special) || fs::is_regular_file(file, error) ? Command::found : Command::unusable;
#else
    const auto status = fs::symlink_status(file, error);
    if (status.type() == fs::file_type::not_found) return Command::absent;
    return fs::is_regular_file(file, error) && ::access(file.c_str(), X_OK) == 0 ? Command::found : Command::unusable;
#endif
}

Command probe(const fs::path& folder, std::string_view command) {
    const auto file = folder / command;
#ifdef _WIN32
    auto result = Command::absent;
    for (const auto* suffix : {L".exe", L".cmd", L".bat", L".ps1"}) {
        const auto entry = probe(fs::path(file) += suffix);
        if (entry == Command::found) return entry;
        result = std::max(result, entry);
    }
    return result;
#else
    return probe(file);
#endif
}
} // namespace

CommandSearch::Found CommandSearch::find(const std::vector<fs::path>& folders, const StopToken& stop) {
    Found found{};
    folders_.resize(folders.size());
    for (auto i = 0uz; i < folders.size(); ++i) {
        // A folder on a network drive can take seconds.
        if (stop.stop_requested()) break;
        if (!folders[i].is_absolute()) continue;
        auto& known = folders_[i];
        // Taken before the search, so a later change is noticed the next time.
        const auto state = folderState(folders[i]);
        const bool reliable = state && settled(*state);
        if (!reliable || known.state != *state) known = {reliable ? *state : FileState{}, {}};
        if (state == FileState{}) continue;
        for (const auto& agent : agentCatalog) {
            const auto id = std::to_underlying(agent.id);
            if (agent.command.empty() || found[id] || known.absent[id]) continue;
            const auto entry = probe(folders[i], agent.command);
            found[id] = entry == Command::found;
            known.absent[id] = reliable && entry == Command::absent;
        }
    }
    return found;
}

Locations localLocations() {
    const auto home = homeFolder();
    Locations result;
    result.searchPath = commandFolders();
    const auto codexHome = folderSetting("CODEX_HOME", under(home, ".codex"));
    result.codex = folderSetting("CODEX_SQLITE_HOME", codexHome);
    result.claude = folderSetting("CLAUDE_CONFIG_DIR", under(home, ".claude"));
    result.openCode = under(folderSetting("XDG_DATA_HOME", under(home, ".local/share")), "opencode");
    return result;
}

std::vector<Agent> detectAgents(const Locations& locations, const StopToken& stop) {
    CommandSearch commands;
    return detectAgents(locations, commands, stop);
}

std::vector<Agent> detectAgents(const Locations& locations, CommandSearch& commands, const StopToken& stop) {
    std::vector<Agent> agents;
    const auto found = commands.find(locations.searchPath, stop);
    for (const auto& info : agentCatalog) {
        Agent agent{info.id, found[std::to_underlying(info.id)], {}, {}, nullptr};
        const auto source = std::ranges::find(sources, info.id, &Source::id);
        if (source != sources.end()) {
            agent.source = source->label;
            agent.file = under(locations.*source->folder, source->name);
            agent.reader = source->reader;
            agent.state = source->state;
        }
        if (agent.executableFound || sourceStatus(agent.file) == Status::ready) agents.push_back(std::move(agent));
    }
    return agents;
}

std::vector<fs::path> sourceFiles(const Locations& locations) {
    std::vector<fs::path> files;
    for (const auto& source : sources) {
        if (auto file = under(locations.*source.folder, source.name); !file.empty()) files.push_back(std::move(file));
    }
    return files;
}

Usage readUsage(const Agent& agent, const StopToken& stop) {
    if (!agent.reader) {
        return Usage{Status::unsupported};
    }
    if (agent.file.empty()) {
        return Usage{Status::missing};
    }
    return agent.reader(agent.file, stop);
}

} // namespace aum
