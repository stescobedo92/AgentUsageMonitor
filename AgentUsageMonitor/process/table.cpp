#include "process/table.h"
#include "platform/resource.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <optional>
#include <chrono>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#elif defined(__APPLE__)
#include <libproc.h>
#include <sys/param.h>
#include <sys/proc.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <ctime>
#endif

namespace aum {
namespace {
namespace fs = std::filesystem;

template<typename Number>
bool parse(std::string_view text, Number& value) {
    const auto* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    return error == std::errc{} && stop == end;
}

#ifdef _WIN32
struct SnapshotTraits {
    using type = HANDLE;
    static type empty() noexcept { return INVALID_HANDLE_VALUE; }
    static void close(type value) noexcept { CloseHandle(value); }
};

// Only plain names can belong to an agent, so other characters do not matter.
std::string plainName(const wchar_t* name) {
    std::string result;
    for (; *name; ++name) result += *name < 0x80 ? static_cast<char>(*name) : '?';
    return result;
}

std::uint64_t ticks(const FILETIME& time) {
    return static_cast<std::uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}

std::uint64_t currentTicks() {
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    return ticks(now);
}

fs::path programOf(HANDLE process) {
    std::wstring path(512, L'\0');
    while (true) {
        auto length = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(process, 0, path.data(), &length)) {
            path.resize(length);
            return path;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || path.size() > 32'768) return {};
        path.resize(path.size() * 8);
    }
}

class SystemProcesses final : public ProcessTable {
public:
    ProcessList list(const StopToken& stop) override {
        const Unique<SnapshotTraits> snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (!snapshot || !Process32FirstW(snapshot.get(), &entry)) {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        }
        ProcessList result;
        result.unitsPerSecond = 10'000'000;
        result.entries.reserve(1024);
        do {
            if (result.entries.size() == maximum) {
                result.complete = false;
                break;
            }
            result.entries.push_back({entry.th32ProcessID, entry.th32ParentProcessID, 0, plainName(entry.szExeFile)});
        } while (!stop.stop_requested() && Process32NextW(snapshot.get(), &entry));
        result.taken = currentTicks();
        return result;
    }

    ProcessDetails details(const ProcessEntry& entry, const ProcessList& list, Detail wanted) override {
        // The identifier cannot be reused while this handle is open.
        const Unique<Closing<HANDLE, CloseHandle>> process(
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.id));
        if (!process) return {GetLastError() == ERROR_ACCESS_DENIED ? Access::denied : Access::gone, 0, {}};
        DWORD code = 0;
        FILETIME created{}, ended{}, kernel{}, user{};
        if (!GetExitCodeProcess(process.get(), &code) || code != STILL_ACTIVE ||
            !GetProcessTimes(process.get(), &created, &ended, &kernel, &user)) {
            return {};
        }
        if (tookOver(ticks(created), list.taken, currentTicks())) return {};
        return {Access::granted, ticks(created), wanted == Detail::program ? programOf(process.get()) : fs::path{}};
    }
};

#elif defined(__APPLE__)
std::optional<proc_bsdinfo> describe(int id) {
    proc_bsdinfo info{};
    // Fails for programs that have ended and for those of other users.
    if (proc_pidinfo(id, PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != static_cast<int>(sizeof(info)) ||
        info.pbi_status == SZOMB) {
        return std::nullopt;
    }
    return info;
}

std::uint64_t creation(const proc_bsdinfo& info) {
    return info.pbi_start_tvsec * 1'000'000 + info.pbi_start_tvusec;
}

class SystemProcesses final : public ProcessTable {
public:
    ProcessList list(const StopToken& stop) override {
        const int expected = proc_listallpids(nullptr, 0);
        if (expected <= 0) throw std::system_error(errno, std::generic_category());
        // Some room for programs that start meanwhile.
        std::vector<int> ids(std::min(static_cast<std::size_t>(expected) + 256, maximum));
        const int found = proc_listallpids(ids.data(), static_cast<int>(ids.size() * sizeof(int)));
        if (found <= 0) throw std::system_error(errno, std::generic_category());
        ProcessList result;
        result.complete = static_cast<std::size_t>(found) < ids.size();
        ids.resize(std::min(ids.size(), static_cast<std::size_t>(found)));
        result.unitsPerSecond = 1'000'000;
        result.entries.reserve(ids.size());
        for (const int id : ids) {
            if (stop.stop_requested()) break;
            const auto info = id > 0 ? describe(id) : std::nullopt;
            if (!info) continue;
            // The second name is longer but can be empty.
            const auto text = [](const auto& field) {
                return std::string(std::begin(field), std::find(std::begin(field), std::end(field), '\0'));
            };
            auto name = text(info->pbi_name);
            if (name.empty()) name = text(info->pbi_comm);
            result.entries.push_back({info->pbi_pid, info->pbi_ppid, creation(*info), std::move(name)});
        }
        result.taken = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
        return result;
    }

    ProcessDetails details(const ProcessEntry& entry, const ProcessList&, Detail wanted) override {
        if (wanted == Detail::creation) return {Access::granted, entry.created, {}};
        std::string path(PROC_PIDPATHINFO_MAXSIZE, '\0');
        const auto id = static_cast<int>(entry.id);
        const int length = proc_pidpath(id, path.data(), static_cast<std::uint32_t>(path.size()));
        const int error = length > 0 ? 0 : errno;
        // Checked afterwards, so the path belongs to the listed program.
        const auto info = describe(id);
        if (!info || creation(*info) != entry.created) return {};
        if (error == EPERM || error == EACCES) return {Access::denied, entry.created, {}};
        path.resize(static_cast<std::size_t>(std::max(length, 0)));
        return {Access::granted, entry.created, path};
    }
};

#else
// `folder` stays bound to one program. Reading through it fails after that program ended,
// also when its identifier is used again.
std::optional<ProcessEntry> readStat(int folder, const char* file) {
    const Descriptor stat(::openat(folder, file, O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    if (!stat) return std::nullopt;
    std::array<char, 1024> text{};
    const auto length = ::read(stat.get(), text.data(), text.size());
    // A full buffer means that the line can be incomplete.
    if (length <= 0 || static_cast<std::size_t>(length) == text.size()) return std::nullopt;
    return parseProcessStat({text.data(), static_cast<std::size_t>(length)});
}

// The program exists, unless the system says otherwise.
Access refused(int error) {
    return error == ENOENT || error == ESRCH ? Access::gone : Access::denied;
}

std::optional<struct statx> describe(int folder, const char* path) {
    struct statx file{};
    // Prefers saved attributes, so a slow network drive matters less.
    constexpr int flags = AT_STATX_DONT_SYNC | AT_NO_AUTOMOUNT;
    if (::statx(folder, path, flags, STATX_INO | STATX_MNT_ID, &file) != 0) return std::nullopt;
    return file;
}

// The system tells a path as it is inside the mount of the program. A container can have its
// own file there, also for a program outside. The path is valid here when it leads to the
// same file, or when the file was removed from a folder of the same mount.
bool validHere(int process, const fs::path& program) {
    const auto theirs = describe(process, "exe");
    if (!theirs) return false;
    const auto ours = describe(AT_FDCWD, program.c_str());
    if (ours && ours->stx_ino == theirs->stx_ino && ours->stx_dev_major == theirs->stx_dev_major &&
        ours->stx_dev_minor == theirs->stx_dev_minor) {
        return true;
    }
    const auto folder = describe(AT_FDCWD, program.parent_path().c_str());
    return folder && (folder->stx_mask & theirs->stx_mask & STATX_MNT_ID) != 0 && folder->stx_mnt_id == theirs->stx_mnt_id;
}

class SystemProcesses final : public ProcessTable {
public:
    ProcessList list(const StopToken& stop) override {
        using Folder = Unique<Closing<DIR*, ::closedir>>;
        const Folder folder(::opendir("/proc"));
        struct statfs kind{};
        if (!folder || ::fstatfs(::dirfd(folder.get()), &kind) != 0) {
            throw std::system_error(errno, std::generic_category());
        }
        if (kind.f_type != PROC_SUPER_MAGIC) {
            throw std::system_error(std::make_error_code(std::errc::no_such_device));
        }
        ProcessList result;
        result.unitsPerSecond = static_cast<std::uint64_t>(std::max(1L, ::sysconf(_SC_CLK_TCK)));
        result.entries.reserve(512);
        while (const auto* entry = ::readdir(folder.get())) {
            if (stop.stop_requested()) break;
            const std::string_view name(static_cast<const char*>(entry->d_name));
            std::uint32_t id = 0;
            if (!parse(name, id)) continue;
            if (result.entries.size() == maximum) {
                result.complete = false;
                break;
            }
            // Programs end at any time, so a failure is normal.
            auto found = readStat(::dirfd(folder.get()), (std::string(name) + "/stat").c_str());
            if (found && found->id == id) result.entries.push_back(std::move(*found));
        }
        timespec now{};
        ::clock_gettime(CLOCK_BOOTTIME, &now);
        result.taken = static_cast<std::uint64_t>(now.tv_sec) * result.unitsPerSecond +
                       static_cast<std::uint64_t>(now.tv_nsec) * result.unitsPerSecond / 1'000'000'000;
        return result;
    }

    ProcessDetails details(const ProcessEntry& entry, const ProcessList&, Detail wanted) override {
        if (wanted == Detail::creation) return {Access::granted, entry.created, {}};
        const Descriptor folder(::open(("/proc/" + std::to_string(entry.id)).c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC));
        if (!folder) return {refused(errno), entry.created, {}};
        const auto same = readStat(folder.get(), "stat");
        if (!same || same->created != entry.created) return {};
        std::array<char, 4096> path{};
        const auto length = ::readlinkat(folder.get(), "exe", path.data(), path.size());
        if (length < 0) return {refused(errno), entry.created, {}};
        std::string_view text(path.data(), static_cast<std::size_t>(length));
        // An update removes the file of a program that is still running.
        constexpr std::string_view removed = " (deleted)";
        if (text.ends_with(removed)) text.remove_suffix(removed.size());
        fs::path program = text;
        // A full buffer means that the path can be incomplete.
        if (static_cast<std::size_t>(length) == path.size() || !validHere(folder.get(), program)) program.clear();
        return {Access::granted, entry.created, std::move(program)};
    }
};
#endif
} // namespace

std::unique_ptr<ProcessTable> systemProcesses() {
    return std::make_unique<SystemProcesses>();
}

std::optional<ProcessEntry> parseProcessStat(std::string_view text) {
    // The name can contain spaces and parentheses, so it ends at the last one.
    const auto open = text.find(" (");
    const auto close = text.rfind(") ");
    if (open == std::string_view::npos || close == std::string_view::npos || close < open + 2) return std::nullopt;
    ProcessEntry entry;
    if (!parse(text.substr(0, open), entry.id)) return std::nullopt;
    entry.name = text.substr(open + 2, close - open - 2);
    auto rest = text.substr(close + 2);
    // Fields as counted in the manual, starting with the third.
    constexpr int state = 3, parent = 4, started = 22;
    for (int field = state; field <= started; ++field) {
        const auto end = std::min(rest.find_first_of(" \n"), rest.size());
        const auto value = rest.substr(0, end);
        if (field == state && (value.size() != 1 || value == "Z" || value == "X" || value == "x")) return std::nullopt;
        if (field == parent && !parse(value, entry.parent)) return std::nullopt;
        if (field == started) return parse(value, entry.created) ? std::optional(std::move(entry)) : std::nullopt;
        if (end == rest.size()) break;
        rest.remove_prefix(end + 1);
    }
    return std::nullopt;
}

} // namespace aum
