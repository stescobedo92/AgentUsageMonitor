#pragma once

#include "core/agent.h"

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace aum {

// Where this user can have installed programs. Explicit, so tests do not depend on the
// real profile.
struct InstallFolders {
    std::filesystem::path home;
    std::filesystem::path codexHome;
    std::filesystem::path localData;    // LOCALAPPDATA, Windows only
    std::filesystem::path roamingData;  // APPDATA, Windows only
    std::filesystem::path programFiles; // Windows only
    std::vector<std::filesystem::path> commands;
};

// Reads only the environment, so it never blocks.
[[nodiscard]] InstallFolders localInstallFolders();
// Follows the links in each folder, because the system reports programs without links.
// Folders that do not exist stay as they are. O(folders) file system calls.
[[nodiscard]] InstallFolders resolve(InstallFolders folders);

// The agent whose command has this file or process name. Ignores ".exe" everywhere, because
// some packages use it on every system. O(log names). Thread-safe.
[[nodiscard]] std::optional<AgentId> agentNamed(std::string_view name);

// True for names that say nothing, because a runtime or an installer chose them. Only the
// location can then tell which program it is. O(length). Thread-safe.
[[nodiscard]] bool isGenericName(std::string_view name);

enum class Place : std::uint8_t {
    elsewhere,
    otherProduct, // A different program of the same vendor
    package,      // The layout of the agent's package, but in an unknown folder
    installed,    // A folder that an official installer or package manager uses for the agent
};

struct Location {
    Place place = Place::elsewhere;
    AgentId agent = AgentId::other;
};

// Compares the path with the known install locations. Never touches the file. O(rules).
// Thread-safe.
[[nodiscard]] Location locate(const std::filesystem::path& program, const InstallFolders& folders);

// True when the path is what the agent's command starts. O(folders) file system calls.
[[nodiscard]] bool isCommandTarget(const std::filesystem::path& program, AgentId agent, const InstallFolders& folders);

} // namespace aum
