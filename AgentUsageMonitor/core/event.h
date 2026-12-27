#pragma once

#include "core/agent.h"

#include <chrono>
#include <compare>

namespace aum {

// Values are stored in the history and sent between processes. Never reorder them.
enum class EventKind : std::uint8_t {
    sessionStarted, taskStarted, taskFinished, permissionRequested,
    toolFailed, sessionEnded, errorOccurred, notification
};

inline constexpr std::array<std::string_view, 8> eventKeys{
    "session-started", "task-started", "task-finished", "permission-requested",
    "tool-failed", "session-ended", "error-occurred", "notification"};

// O(1). Empty for a value outside the enumeration. Thread-safe.
constexpr std::string_view eventKey(EventKind kind) noexcept {
    const auto index = std::to_underlying(kind);
    return index < eventKeys.size() ? eventKeys[index] : std::string_view{};
}

// Exact match over the fixed list, so O(1) for any input. Thread-safe.
constexpr std::optional<EventKind> findEvent(std::string_view key) noexcept {
    for (auto i = 0uz; i < eventKeys.size(); ++i) {
        if (eventKeys[i] == key) return static_cast<EventKind>(i);
    }
    return std::nullopt;
}

// A process identifier can be reused, so the creation time is part of the identity.
// The unit of the time depends on the platform. Compare it only with times of the same device.
struct ProcessKey {
    std::uint32_t id = 0;
    std::uint64_t created = 0;
    auto operator<=>(const ProcessKey&) const = default;
};

// Keyed hash of an agent's session identifier. The original never leaves the hook command.
using SessionKey = std::array<std::uint8_t, 16>;

// Deliberately has no field for text, paths or payloads.
struct Event {
    EventKind kind;
    AgentId agent;
    std::chrono::sys_time<std::chrono::milliseconds> at;
    std::optional<SessionKey> session;
    std::optional<ProcessKey> process;
    bool operator==(const Event&) const = default;
};

} // namespace aum
