#include "platform/local_file.h"
#include "platform/resource.h"

#include <algorithm>
#include <ctime>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#endif

namespace aum {
namespace fs = std::filesystem;

namespace {
#ifdef _WIN32
// Never constructed with INVALID_HANDLE_VALUE.
using Handle = Unique<Closing<HANDLE, CloseHandle>>;
#endif

enum class Entry : std::uint8_t { missing, directory, singleFile, other };

#ifdef _WIN32
// Explains the last failed call. A name that Windows cannot store does not exist either.
Entry failedEntry() noexcept {
    switch (GetLastError()) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME: return Entry::missing;
    default: return Entry::other;
    }
}
#endif

// Describes one path without following a link. Uses the system directly because
// std::filesystem::hard_link_count allocates inside a noexcept function on Windows,
// which would end the app when memory runs out.
Entry inspect(const fs::path& path) noexcept {
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return failedEntry();
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) return Entry::other;
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) return Entry::directory;
    const auto raw = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    // Agents replace their files, so the entry can vanish between both calls.
    if (raw == INVALID_HANDLE_VALUE) return failedEntry();
    const Handle handle(raw);
    BY_HANDLE_FILE_INFORMATION info{};
    const bool single = GetFileType(raw) == FILE_TYPE_DISK && GetFileInformationByHandle(raw, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        info.nNumberOfLinks == 1;
    return single ? Entry::singleFile : Entry::other;
#else
    struct stat info{};
    if (::lstat(path.c_str(), &info)) return errno == ENOENT || errno == ENOTDIR ? Entry::missing : Entry::other;
    if (S_ISDIR(info.st_mode)) return Entry::directory;
    return S_ISREG(info.st_mode) && info.st_nlink == 1 ? Entry::singleFile : Entry::other;
#endif
}

// Checks in traversal order, before following any directory redirect.
Entry resolve(const fs::path& path) {
    if (!usablePath(path) || !path.has_filename()) return Entry::other;
    auto current = path.root_path();
    for (const auto& part : path.relative_path()) {
        if (part == "..") return Entry::other;
        current /= part;
        const auto entry = inspect(current);
        if (entry == Entry::missing || current == path) return entry;
        if (entry != Entry::directory) return Entry::other;
    }
    return Entry::other;
}

#ifdef _WIN32
struct Opened {
    Handle handle;
    BY_HANDLE_FILE_INFORMATION info{};
    explicit operator bool() const noexcept { return static_cast<bool>(handle); }
};

// Validates the actual open handle. Never reopen by name after measuring it.
Opened openPlain(const fs::path& file, DWORD sharing) noexcept {
    Opened result;
    const auto raw = CreateFileW(file.c_str(), GENERIC_READ, sharing, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return result;
    Handle handle(raw);
    if (GetFileType(raw) == FILE_TYPE_DISK && GetFileInformationByHandle(raw, &result.info) &&
        !(result.info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        result.info.nNumberOfLinks == 1) {
        result.handle = std::move(handle);
    }
    return result;
}

constexpr std::uint64_t joined(DWORD high, DWORD low) noexcept {
    return (std::uint64_t{high} << 32) | low;
}

std::optional<FileState> stateOf(const fs::path& path, DWORD flags) noexcept {
    const auto raw = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | flags, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        return failedEntry() == Entry::missing ? std::optional(FileState{}) : std::nullopt;
    }
    const Handle handle(raw);
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO times{};
    if (!GetFileInformationByHandle(raw, &info) ||
        !GetFileInformationByHandleEx(raw, FileBasicInfo, &times, sizeof(times))) {
        return std::nullopt;
    }
    return FileState{info.dwVolumeSerialNumber, joined(info.nFileIndexHigh, info.nFileIndexLow),
                     joined(info.nFileSizeHigh, info.nFileSizeLow), times.LastWriteTime.QuadPart,
                     times.ChangeTime.QuadPart};
}
#else
struct Opened {
    Descriptor handle;
    struct stat info{};
    explicit operator bool() const noexcept { return static_cast<bool>(handle); }
};

Opened openPlain(const fs::path& file) noexcept {
    Opened result;
    Descriptor input(::open(file.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (input && !::fstat(input.get(), &result.info) && S_ISREG(result.info.st_mode) &&
        result.info.st_nlink == 1 && result.info.st_size >= 0) {
        result.handle = std::move(input);
    }
    return result;
}

constexpr std::int64_t nanoseconds(const timespec& time) noexcept {
    return std::int64_t{time.tv_sec} * 1'000'000'000 + time.tv_nsec;
}

std::optional<FileState> stateOf(int result, const struct stat& info) noexcept {
    if (result) return errno == ENOENT || errno == ENOTDIR ? std::optional(FileState{}) : std::nullopt;
#ifdef __APPLE__
    const auto& written = info.st_mtimespec;
    const auto& changed = info.st_ctimespec;
#else
    const auto& written = info.st_mtim;
    const auto& changed = info.st_ctim;
#endif
    return FileState{static_cast<std::uint64_t>(info.st_dev), static_cast<std::uint64_t>(info.st_ino),
                     static_cast<std::uint64_t>(info.st_size), nanoseconds(written), nanoseconds(changed)};
}
#endif
} // namespace

bool usablePath(const fs::path& path) {
    if (!path.is_absolute() || path.native().contains(fs::path::value_type{})) {
        return false;
    }
#ifdef _WIN32
    // Exclude UNC and device paths, alternate data streams and mapped network drives.
    if (path.root_name().native().size() != 2 || path.native().find(L':', 2) != std::wstring::npos) {
        return false;
    }
    const auto drive = GetDriveTypeW(path.root_path().c_str());
    return drive == DRIVE_FIXED || drive == DRIVE_REMOVABLE || drive == DRIVE_RAMDISK;
#else
    return true;
#endif
}

Status sourceStatus(const fs::path& file) {
    if (file.empty()) return Status::missing;
    switch (resolve(file)) {
    case Entry::singleFile: return Status::ready;
    case Entry::missing: return Status::missing;
    default: return Status::inaccessible;
    }
}

bool plainDirectory(const fs::path& directory) {
    return resolve(directory) == Entry::directory;
}

std::expected<std::string, Status> readCacheFile(const fs::path& file) {
    constexpr std::unexpected failure(Status::inaccessible);
    constexpr auto maxBytes = 4uz * 1024 * 1024;
#ifdef _WIN32
    // Without write sharing, the file cannot change during the read.
    const auto input = openPlain(file, FILE_SHARE_READ | FILE_SHARE_DELETE);
    if (!input || input.info.nFileSizeHigh || input.info.nFileSizeLow > maxBytes) return failure;
    const auto size = input.info.nFileSizeLow;
    std::string contents(size, '\0');
    DWORD count = 0;
    char extra = 0;
    if (!ReadFile(input.handle.get(), contents.data(), size, &count, nullptr) || count != size ||
        !ReadFile(input.handle.get(), &extra, 1, &count, nullptr) || count != 0) {
        return failure;
    }
#else
    const auto input = openPlain(file);
    if (!input || static_cast<std::uintmax_t>(input.info.st_size) > maxBytes) return failure;
    std::string contents(static_cast<std::size_t>(input.info.st_size) + 1, '\0');
    std::size_t offset = 0;
    while (offset < contents.size()) {
        const auto rest = std::span(contents).subspan(offset);
        const auto count = ::read(input.handle.get(), rest.data(), rest.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return failure;
        if (count == 0) break;
        offset += static_cast<std::size_t>(count);
    }
    if (offset != contents.size() - 1) return failure;
    contents.resize(offset);
#endif
    return contents;
}

std::size_t readPart(const fs::path& file, std::uint64_t offset, std::span<std::byte> buffer) noexcept {
#ifdef _WIN32
    const auto input = openPlain(file, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    if (!input) return 0;
    OVERLAPPED position{};
    position.Offset = static_cast<DWORD>(offset);
    position.OffsetHigh = static_cast<DWORD>(offset >> 32);
    DWORD count = 0;
    const auto wanted = static_cast<DWORD>(std::min(buffer.size(), 4096uz));
    return ReadFile(input.handle.get(), buffer.data(), wanted, &count, &position) ? count : 0;
#else
    const auto input = openPlain(file);
    if (!input) return 0;
    const auto count = ::pread(input.handle.get(), buffer.data(), buffer.size(), static_cast<off_t>(offset));
    return count > 0 ? static_cast<std::size_t>(count) : 0;
#endif
}

std::optional<FileState> fileState(const fs::path& file) noexcept {
#ifdef _WIN32
    return stateOf(file, FILE_FLAG_OPEN_REPARSE_POINT);
#else
    struct stat info{};
    return stateOf(::lstat(file.c_str(), &info), info);
#endif
}

std::optional<FileState> folderState(const fs::path& folder) noexcept {
#ifdef _WIN32
    return stateOf(folder, 0);
#else
    struct stat info{};
    return stateOf(::stat(folder.c_str(), &info), info);
#endif
}

bool settled(const FileState& state) noexcept {
    if (state == FileState{}) return true;
    // FAT volumes store times in steps of two seconds and have no change time.
    if (state.changed == 0) return false;
    const auto latest = std::max(state.written, state.changed);
#ifdef _WIN32
    constexpr std::int64_t second = 10'000'000;
    FILETIME time{};
    GetSystemTimePreciseAsFileTime(&time);
    const auto now = static_cast<std::int64_t>(joined(time.dwHighDateTime, time.dwLowDateTime));
#else
    constexpr std::int64_t second = 1'000'000'000;
    timespec time{};
    if (::clock_gettime(CLOCK_REALTIME, &time)) return false;
    const auto now = nanoseconds(time);
#endif
    return now - latest > 2 * second;
}

} // namespace aum
