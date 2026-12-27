#include "collectors/readers.h"
#include "platform/local_file.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace aum {
namespace {
namespace fs = std::filesystem;
using Native = fs::path::string_type;

Native environment(const char* key) {
#ifdef _WIN32
    wchar_t* buffer = nullptr;
    if (_wdupenv_s(&buffer, nullptr, fs::path(key).c_str()) != 0 || !buffer) {
        return {};
    }
    std::unique_ptr<wchar_t, decltype(&std::free)> value(buffer, std::free);
    return value.get();
#else
    const auto* value = std::getenv(key);
    return value ? value : "";
#endif
}

fs::path absoluteSetting(const char* key, const fs::path& fallback = {}) {
    const fs::path path = environment(key);
    if (path.empty()) {
        return fallback;
    }
    return usablePath(path) ? path : fs::path{};
}

fs::path under(const fs::path& base, const fs::path& child) {
    return base.empty() ? fs::path{} : base / child;
}

bool executable(const fs::path& file) {
    std::error_code error;
    if (!fs::is_regular_file(file, error)) {
        return false;
    }
#ifdef _WIN32
    return true;
#else
    return ::access(file.c_str(), X_OK) == 0;
#endif
}

bool installed(const Locations& locations, std::string_view command, const StopToken& stop) {
    return std::ranges::any_of(locations.searchPath, [&](const fs::path& directory) {
        // A directory on a network drive can take seconds.
        if (stop.stop_requested() || !directory.is_absolute()) return false;
        const auto file = directory / command;
#ifdef _WIN32
        return std::ranges::any_of(std::array{L".exe", L".cmd", L".bat", L".ps1"},
                                   [&](const wchar_t* suffix) { return executable(fs::path(file) += suffix); });
#else
        return executable(file);
#endif
    });
}
} // namespace

Locations localLocations() {
    Locations result;
#ifdef _WIN32
    const auto home = absoluteSetting("USERPROFILE");
    constexpr auto separator = L';';
#else
    const auto home = absoluteSetting("HOME");
    constexpr auto separator = ':';
#endif
    auto append = [&](fs::path directory) {
        if (usablePath(directory) && std::ranges::find(result.searchPath, directory) == result.searchPath.end()) {
            result.searchPath.push_back(std::move(directory));
        }
    };

    const auto path = environment("PATH");
    for (Native::size_type start = 0; start < path.size();) {
        const auto end = path.find(separator, start);
        auto entry = path.substr(start, end - start);
#ifdef _WIN32
        if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"') {
            entry = entry.substr(1, entry.size() - 2);
        }
#endif
        append(entry);
        if (end == Native::npos) {
            break;
        }
        start = end + 1;
    }
    append(under(home, ".local/bin"));
    append(under(home, ".opencode/bin"));
    append(under(home, ".npm-global/bin"));
#ifdef _WIN32
    append(under(absoluteSetting("APPDATA"), "npm"));
    append(under(absoluteSetting("LOCALAPPDATA"), "Microsoft/WinGet/Links"));
#else
    append("/usr/local/bin");
    append("/usr/bin");
#ifdef __APPLE__
    append("/opt/homebrew/bin");
#endif
#endif
    const auto codexHome = absoluteSetting("CODEX_HOME", under(home, ".codex"));
    result.codex = absoluteSetting("CODEX_SQLITE_HOME", codexHome);
    result.claude = absoluteSetting("CLAUDE_CONFIG_DIR", under(home, ".claude"));
    result.openCode = under(absoluteSetting("XDG_DATA_HOME", under(home, ".local/share")), "opencode");
    return result;
}

std::vector<Agent> detectAgents(const Locations& locations, const StopToken& stop) {
    std::vector<Agent> agents;
    const auto add = [&](AgentId id, std::string_view source = {}, const fs::path& file = {}, Reader reader = nullptr) {
        const bool found = installed(locations, agentInfo(id).command, stop);
        if (found || sourceStatus(file) == Status::ready) {
            agents.push_back({id, found, source, file, reader});
        }
    };
    add(AgentId::codex, "state_5.sqlite · per thread", under(locations.codex, "state_5.sqlite"), readCodex);
    add(AgentId::claude, "stats-cache.json · per model", under(locations.claude, "stats-cache.json"), readClaude);
    add(AgentId::openCode, "opencode.db · per session", under(locations.openCode, "opencode.db"), readOpenCode);
    add(AgentId::gemini);
    add(AgentId::copilot);
    add(AgentId::aider);
    return agents;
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
