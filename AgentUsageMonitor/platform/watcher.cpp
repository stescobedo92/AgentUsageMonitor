#include "platform/watcher.h"
#include "platform/error.h"
#include "platform/local_file.h"
#include "platform/resource.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <optional>
#include <set>
#include <span>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__) && !defined(AUM_KQUEUE)
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#else
#include <fcntl.h>
#include <sys/event.h>
#endif

namespace aum {
namespace {
namespace fs = std::filesystem;
using std::chrono::milliseconds;

// What is watched under one name. A different file under the same name needs a new watch.
struct Identity {
    std::uint64_t volume;
    std::uint64_t id;
    bool operator==(const Identity&) const = default;
};

std::optional<Identity> identityOf(const fs::path& path) {
    const auto state = fileState(path);
    if (!state || *state == FileState{}) return std::nullopt;
    return Identity{state->volume, state->id};
}

std::set<fs::path> foldersOf(const std::vector<fs::path>& files) {
    std::set<fs::path> folders;
    for (const auto& file : files) {
        auto folder = file.parent_path();
        if (plainDirectory(folder)) folders.insert(std::move(folder));
    }
    return folders;
}
} // namespace

#ifdef _WIN32

struct Watcher::State {
    struct Folder {
        fs::path path;
        Identity identity;
        Unique<Closing<HANDLE, FindCloseChangeNotification>> changes;
    };
    Unique<Closing<HANDLE, CloseHandle>> request;
    std::vector<Folder> folders;
};

Watcher::Watcher() : state_(std::make_unique<State>()) {
    state_->request.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!state_->request) throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
}

void Watcher::watch(const std::vector<fs::path>& files) {
    const auto wanted = foldersOf(files);
    std::erase_if(state_->folders, [&](const State::Folder& folder) {
        return !wanted.contains(folder.path) || identityOf(folder.path) != folder.identity;
    });
    for (const auto& path : wanted) {
        if (std::ranges::contains(state_->folders, path, &State::Folder::path)) continue;
        // An open folder would prevent the removal of its drive.
        if (GetDriveTypeW(path.root_path().c_str()) != DRIVE_FIXED) continue;
        const auto identity = identityOf(path);
        if (!identity || state_->folders.size() + 1 >= MAXIMUM_WAIT_OBJECTS) continue;
        State::Folder folder{path, *identity, {}};
        // Reports that something changed without telling the names.
        const auto raw = FindFirstChangeNotificationW(path.c_str(), FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
        if (raw == INVALID_HANDLE_VALUE) continue;
        folder.changes.reset(raw);
        state_->folders.push_back(std::move(folder));
    }
}

Wake Watcher::wait(milliseconds limit, bool changes) {
    std::array<HANDLE, MAXIMUM_WAIT_OBJECTS> handles{state_->request.get()};
    DWORD count = 1;
    if (changes) {
        for (const auto& folder : state_->folders) handles[count++] = folder.changes.get();
    }
    const auto time = static_cast<DWORD>(std::clamp<std::int64_t>(limit.count(), 0, INFINITE - 1));
    const auto result = WaitForMultipleObjects(count, handles.data(), FALSE, time);
    if (result == WAIT_OBJECT_0) return Wake::request;
    if (result == WAIT_TIMEOUT) return Wake::timeout;
    const auto index = result - WAIT_OBJECT_0 - 1;
    if (result == WAIT_FAILED || index >= state_->folders.size()) {
        const auto error = static_cast<int>(GetLastError());
        // Without folders, the next wait can only end by a request or by time.
        state_->folders.clear();
        throw std::system_error(error, std::system_category());
    }
    if (!FindNextChangeNotification(state_->folders[index].changes.get())) {
        // The folder was removed. The next watch() finds a new one.
        state_->folders.erase(state_->folders.begin() + static_cast<std::ptrdiff_t>(index));
    }
    return Wake::change;
}

void Watcher::wake() noexcept {
    SetEvent(state_->request.get());
}

#elif defined(__linux__) && !defined(AUM_KQUEUE)

struct Watcher::State {
    struct Entry {
        fs::path path;
        Identity identity;
        int watch;
    };
    Descriptor request;
    Descriptor changes;
    std::vector<Entry> entries;
};

Watcher::Watcher() : state_(std::make_unique<State>()) {
    state_->request.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
    if (!state_->request) throw std::system_error(errno, std::generic_category());
    // Without inotify, only the regular checks find changes.
    state_->changes.reset(::inotify_init1(IN_CLOEXEC | IN_NONBLOCK));
}

void Watcher::watch(const std::vector<fs::path>& files) {
    if (!state_->changes) return;
    // New and replaced files change the folder. Written ones only change themselves.
    std::vector<std::pair<fs::path, std::uint32_t>> wanted;
    for (const auto& folder : foldersOf(files)) {
        wanted.emplace_back(folder, IN_CREATE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_ONLYDIR);
    }
    for (const auto& file : files) {
        for (const char* suffix : {"", "-wal"}) {
            auto path = file;
            path += suffix;
            if (sourceStatus(path) == Status::ready) wanted.emplace_back(std::move(path), IN_MODIFY);
        }
    }
    std::erase_if(state_->entries, [&](const State::Entry& entry) {
        if (std::ranges::contains(wanted, entry.path, &decltype(wanted)::value_type::first) &&
            identityOf(entry.path) == entry.identity) {
            return false;
        }
        // Fails when the system already removed the watch together with the file.
        static_cast<void>(::inotify_rm_watch(state_->changes.get(), entry.watch));
        return true;
    });
    for (auto& [path, events] : wanted) {
        if (std::ranges::contains(state_->entries, path, &State::Entry::path)) continue;
        const auto identity = identityOf(path);
        if (!identity) continue;
        const int watch = ::inotify_add_watch(state_->changes.get(), path.c_str(), events | IN_DONT_FOLLOW);
        if (watch >= 0) state_->entries.push_back({std::move(path), *identity, watch});
    }
}

Wake Watcher::wait(milliseconds limit, bool changes) {
    std::array waits{pollfd{state_->request.get(), POLLIN, 0},
                     // A negative descriptor is ignored.
                     pollfd{changes ? state_->changes.get() : -1, POLLIN, 0}};
    const auto until = std::chrono::steady_clock::now() + limit;
    while (true) {
        const auto rest = std::chrono::ceil<milliseconds>(until - std::chrono::steady_clock::now()).count();
        const int ready = ::poll(waits.data(), waits.size(), static_cast<int>(std::clamp<std::int64_t>(rest, 0, 86'400'000)));
        if (ready == 0) return Wake::timeout;
        if (ready > 0) break;
        if (errno != EINTR) throw std::system_error(errno, std::generic_category());
    }
    if (waits[0].revents) {
        std::uint64_t count = 0;
        [[maybe_unused]] const auto size = ::read(state_->request.get(), &count, sizeof(count));
        return Wake::request;
    }
    std::array<char, 4096> buffer{};
    while (true) {
        const auto size = ::read(state_->changes.get(), buffer.data(), buffer.size());
        if (size <= 0) return Wake::change;
        // Each message is a header and a file name, which is skipped.
        const auto messages = std::span<const char>(buffer).first(static_cast<std::size_t>(size));
        inotify_event event{};
        for (auto at = 0uz; at + sizeof(event) <= messages.size(); at += sizeof(event) + event.len) {
            std::memcpy(&event, messages.subspan(at).data(), sizeof(event));
            // The file is gone, and a new one can receive the same identity.
            if (event.mask & IN_IGNORED) {
                std::erase_if(state_->entries, [gone = event.wd](const State::Entry& entry) {
                    return entry.watch == gone;
                });
            }
        }
    }
}

void Watcher::wake() noexcept {
    const std::uint64_t one = 1;
    // Fails only when a wake is already pending.
    [[maybe_unused]] const auto size = ::write(state_->request.get(), &one, sizeof(one));
}

#else

#ifndef O_EVTONLY
#define O_EVTONLY O_RDONLY
#endif

struct Watcher::State {
    struct Entry {
        fs::path path;
        Identity identity;
        Descriptor file;
    };
    std::vector<Entry> entries;
    // The second queue has no files, so constant writing cannot disturb a wait for requests.
    Descriptor all;
    Descriptor requests;
    // Decides whether there is a request. The events in both queues only end a wait.
    std::atomic<bool> requested = false;
    bool changed = false;
};

namespace {
bool control(const Descriptor& queue, std::uintptr_t id, int filter, int flags, unsigned int notes) noexcept {
    struct kevent change{};
    EV_SET(&change, id, static_cast<short>(filter), static_cast<unsigned short>(flags), notes, 0, nullptr);
    return ::kevent(queue.get(), &change, 1, nullptr, 0, nullptr) == 0;
}
} // namespace

Watcher::Watcher() : state_(std::make_unique<State>()) {
    for (auto* queue : {&state_->all, &state_->requests}) {
        queue->reset(::kqueue());
        if (!*queue || !control(*queue, 0, EVFILT_USER, EV_ADD | EV_CLEAR, 0)) {
            throw std::system_error(errno, std::generic_category());
        }
    }
}

void Watcher::watch(const std::vector<fs::path>& files) {
    // New and replaced files change the folder. Written ones only change themselves.
    std::vector<fs::path> wanted;
    for (const auto& folder : foldersOf(files)) wanted.push_back(folder);
    for (const auto& file : files) {
        for (const char* suffix : {"", "-wal"}) {
            auto path = file;
            path += suffix;
            if (sourceStatus(path) == Status::ready) wanted.push_back(std::move(path));
        }
    }
    std::erase_if(state_->entries, [&](const State::Entry& entry) {
        if (std::ranges::contains(wanted, entry.path) && identityOf(entry.path) == entry.identity) return false;
        // Closing the file does this too on macOS, but not in every implementation.
        static_cast<void>(control(state_->all, static_cast<std::uintptr_t>(entry.file.get()), EVFILT_VNODE, EV_DELETE, 0));
        return true;
    });
    for (auto& path : wanted) {
        if (std::ranges::contains(state_->entries, path, &State::Entry::path)) continue;
        const auto identity = identityOf(path);
        // This mode only allows waiting for events and does not keep a volume busy.
        Descriptor file(::open(path.c_str(), O_EVTONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
        if (!identity || !file) continue;
        if (!control(state_->all, static_cast<std::uintptr_t>(file.get()), EVFILT_VNODE, EV_ADD | EV_CLEAR,
                     NOTE_WRITE | NOTE_EXTEND | NOTE_DELETE | NOTE_RENAME)) continue;
        state_->entries.push_back({std::move(path), *identity, std::move(file)});
    }
}

Wake Watcher::wait(milliseconds limit, bool changes) {
    const auto until = std::chrono::steady_clock::now() + limit;
    while (true) {
        if (state_->requested.exchange(false)) return Wake::request;
        if (changes && std::exchange(state_->changed, false)) return Wake::change;
        const auto rest = std::max(std::chrono::steady_clock::duration::zero(), until - std::chrono::steady_clock::now());
        const auto whole = std::chrono::floor<std::chrono::seconds>(rest);
        const timespec time{static_cast<time_t>(whole.count()),
                            static_cast<long>(std::chrono::nanoseconds(rest - whole).count())};
        std::array<struct kevent, 16> events{};
        const auto& queue = changes ? state_->all : state_->requests;
        const int count = ::kevent(queue.get(), nullptr, 0, events.data(), static_cast<int>(events.size()), &time);
        if (count < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category());
        }
        if (count == 0) return Wake::timeout;
        for (const auto& event : std::span(events).first(static_cast<std::size_t>(count))) {
            state_->changed |= event.filter == EVFILT_VNODE;
        }
    }
}

void Watcher::wake() noexcept {
    state_->requested = true;
    for (const auto* queue : {&state_->all, &state_->requests}) {
        static_cast<void>(control(*queue, 0, EVFILT_USER, 0, NOTE_TRIGGER));
    }
}

#endif

Watcher::~Watcher() = default;

} // namespace aum
