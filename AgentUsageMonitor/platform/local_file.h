#pragma once

#include "core/usage.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>

namespace aum {

// Accepts absolute paths on local drives only. O(length). Thread-safe.
[[nodiscard]] bool usablePath(const std::filesystem::path& path);

// Checks each component without following links. A missing source is distinct from an
// unsafe one. O(components). Thread-safe, but the result can be outdated on return.
[[nodiscard]] Status sourceStatus(const std::filesystem::path& file);

// True for a local folder that is reached without following a link. O(components). Thread-safe.
[[nodiscard]] bool plainDirectory(const std::filesystem::path& directory);

// Validates the open handle, not the name. Fails when the file is unsafe, unreadable,
// changing or larger than 4 MiB. O(size). Thread-safe.
[[nodiscard]] std::expected<std::string, Status> readCacheFile(const std::filesystem::path& file);

// Reads a few bytes of a file that another program may be writing. Returns how many were
// read, or 0 when the file is unsafe or unreadable. O(1) metadata calls. Thread-safe.
[[nodiscard]] std::size_t readPart(const std::filesystem::path& file, std::uint64_t offset,
                                   std::span<std::byte> buffer) noexcept;

// Metadata that differs after a file was written or replaced. A missing file has all zeros.
struct FileState {
    std::uint64_t volume = 0;
    std::uint64_t id = 0;
    std::uint64_t size = 0;
    std::int64_t written = 0; // Last write, in the units of the system
    std::int64_t changed = 0; // Last change of content or metadata
    bool operator==(const FileState&) const = default;
};

// Describes a file without following a link at its end. Nothing when the system refuses.
// O(1). Thread-safe.
[[nodiscard]] std::optional<FileState> fileState(const std::filesystem::path& file) noexcept;

// Describes a folder and follows links. Its state differs after an entry was added, renamed
// or removed. Nothing when the system refuses. O(1). Thread-safe.
[[nodiscard]] std::optional<FileState> folderState(const std::filesystem::path& folder) noexcept;

// False when the last change is so recent that another one could leave the same times.
[[nodiscard]] bool settled(const FileState& state) noexcept;

} // namespace aum
