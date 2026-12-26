#include "platform/local_file.h"

#include <memory>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace aum {
namespace fs = std::filesystem;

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
        std::error_code error;
        const auto status = fs::symlink_status(current, error);
        if (status.type() == fs::file_type::not_found) return Status::missing;
        if (error || fs::is_symlink(status)) return Status::inaccessible;
#ifdef _WIN32
        const auto attrs = GetFileAttributesW(current.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
            return Status::inaccessible;
        }
#endif
        if (current == file) {
            return fs::is_regular_file(status) && fs::hard_link_count(current, error) == 1 && !error
                ? Status::ready : Status::inaccessible;
        }
        if (!fs::is_directory(status)) return Status::inaccessible;
    }
    return Status::inaccessible;
}

std::expected<std::string, Status> readCacheFile(const fs::path& file) {
    constexpr std::unexpected failure(Status::inaccessible);
    constexpr std::size_t maxBytes = 4 * 1024 * 1024;
    // Validate the actual open handle. Never reopen by name after measuring it.
#ifdef _WIN32
    HANDLE raw = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return failure;
    const std::unique_ptr<void, decltype(&CloseHandle)> handle(raw, CloseHandle);
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(raw) != FILE_TYPE_DISK || !GetFileInformationByHandle(raw, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nNumberOfLinks != 1 || info.nFileSizeHigh || info.nFileSizeLow > maxBytes) {
        return failure;
    }
    std::string contents(info.nFileSizeLow, '\0');
    DWORD count = 0;
    char extra;
    if (!ReadFile(raw, contents.data(), info.nFileSizeLow, &count, nullptr) ||
        count != info.nFileSizeLow || !ReadFile(raw, &extra, 1, &count, nullptr) || count != 0) {
        return failure;
    }
#else
    struct Descriptor {
        int fd;
        ~Descriptor() { if (fd >= 0) ::close(fd); }
    };
    const Descriptor input{::open(file.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
    struct stat info{};
    if (input.fd < 0 || ::fstat(input.fd, &info) || !S_ISREG(info.st_mode) ||
        info.st_nlink != 1 || info.st_size < 0 || static_cast<std::uintmax_t>(info.st_size) > maxBytes) {
        return failure;
    }
    std::string contents(static_cast<std::size_t>(info.st_size) + 1, '\0');
    std::size_t offset = 0;
    while (offset < contents.size()) {
        const auto count = ::read(input.fd, contents.data() + offset, contents.size() - offset);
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
