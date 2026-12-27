#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace aum {

// Values are stored in the history and sent between processes. Never reorder them.
enum class AgentId : std::uint8_t { codex, claude, openCode, gemini, copilot, aider, cursor, other };

struct AgentInfo {
    AgentId id;
    std::string_view key;     // Stable name for commands and settings
    std::string_view name;    // Name shown to people
    std::string_view command; // Executable name, empty when none is searched
};

inline constexpr std::array<AgentInfo, 8> agentCatalog{{
    {AgentId::codex, "codex", "Codex", "codex"},
    {AgentId::claude, "claude", "Claude Code", "claude"},
    {AgentId::openCode, "opencode", "OpenCode", "opencode"},
    {AgentId::gemini, "gemini", "Gemini CLI", "gemini"},
    {AgentId::copilot, "copilot", "GitHub Copilot CLI", "copilot"},
    {AgentId::aider, "aider", "Aider", "aider"},
    {AgentId::cursor, "cursor", "Cursor", ""},
    {AgentId::other, "other", "Agent", ""},
}};

// The array index is the numeric value of the identifier.
constexpr bool catalogIsOrdered() {
    for (auto i = 0uz; i < agentCatalog.size(); ++i) {
        if (std::to_underlying(agentCatalog[i].id) != i) return false;
    }
    return true;
}
static_assert(catalogIsOrdered());

// O(1). Unknown numeric values describe a generic agent. Thread-safe.
constexpr const AgentInfo& agentInfo(AgentId id) noexcept {
    const auto index = std::to_underlying(id);
    return index < agentCatalog.size() ? agentCatalog[index] : agentCatalog.back();
}

// Exact match over the fixed catalog, so O(1) for any input. Thread-safe.
constexpr std::optional<AgentId> findAgent(std::string_view key) noexcept {
    const auto found = std::ranges::find(agentCatalog, key, &AgentInfo::key);
    return found == agentCatalog.end() ? std::nullopt : std::optional(found->id);
}

} // namespace aum
