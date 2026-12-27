#include "platform/local_file.h"
#include "platform/resource.h"

#include <cstdint>
#include <span>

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
    if (!usablePath(file) || !file.has_filename()) return Status::inaccessible;

    // Check in traversal order, before following any directory redirects.
    auto current = file.root_path();
    for (const auto& part : file.relative_path()) {
        if (part == "..") return Status::inaccessible;
        current /= part;
        const auto entry = inspect(current);
        if (entry == Entry::missing) return Status::missing;
        if (current == file) return entry == Entry::singleFile ? Status::ready : Status::inaccessible;
        if (entry != Entry::directory) return Status::inaccessible;
    }
    return Status::inaccessible;
}

std::expected<std::string, Status> readCacheFile(const fs::path& file) {
    constexpr std::unexpected failure(Status::inaccessible);
    constexpr auto maxBytes = 4uz * 1024 * 1024;
    // Validate the actual open handle. Never reopen by name after measuring it.
#ifdef _WIN32
    HANDLE raw = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return failure;
    const Handle handle(raw);
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(raw) != FILE_TYPE_DISK || !GetFileInformationByHandle(raw, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nNumberOfLinks != 1 || info.nFileSizeHigh || info.nFileSizeLow > maxBytes) {
        return failure;
    }
    std::string contents(info.nFileSizeLow, '\0');
    DWORD count = 0;
    char extra = 0;
    if (!ReadFile(raw, contents.data(), info.nFileSizeLow, &count, nullptr) ||
        count != info.nFileSizeLow || !ReadFile(raw, &extra, 1, &count, nullptr) || count != 0) {
        return failure;
    }
#else
    const Descriptor input(::open(file.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat info{};
    if (!input || ::fstat(input.get(), &info) || !S_ISREG(info.st_mode) ||
        info.st_nlink != 1 || info.st_size < 0 || static_cast<std::uintmax_t>(info.st_size) > maxBytes) {
        return failure;
    }
    std::string contents(static_cast<std::size_t>(info.st_size) + 1, '\0');
    std::size_t offset = 0;
    while (offset < contents.size()) {
        const auto rest = std::span(contents).subspan(offset);
        const auto count = ::read(input.get(), rest.data(), rest.size());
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

} // namespace aum
