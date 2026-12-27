#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace aum {

// These functions read the environment of this process only. Do not call them while another
// thread changes it.

// A folder from an environment variable. Uses `fallback` when the variable is not set, and
// an empty path when its value is unsafe or relative. O(length).
[[nodiscard]] std::filesystem::path folderSetting(const char* name, const std::filesystem::path& fallback = {});

// True when the variable exists, also without a value. O(length).
[[nodiscard]] bool isSet(const char* name);

// Nothing when the variable is not set or is not a plain decimal number. O(length).
[[nodiscard]] std::optional<std::uint32_t> numberSetting(const char* name);

// Empty when the user has no usable profile folder.
[[nodiscard]] std::filesystem::path homeFolder();

// `base / child`, or empty when there is no base.
[[nodiscard]] std::filesystem::path under(const std::filesystem::path& base, const std::filesystem::path& child);

// Where commands are found: PATH in its order, then common folders that a desktop session
// may lack. Each folder appears once. O(n log n).
[[nodiscard]] std::vector<std::filesystem::path> commandFolders();

} // namespace aum
