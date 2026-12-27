#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace aum {

enum class Wake : std::uint8_t { timeout, request, change };

// Waits until files may have changed. A change is only a hint to look again, because the
// system can also report unrelated files. It can miss one too: Windows reports a file that
// another program keeps open only when its content reaches the disk. Callers must also
// check from time to time.
//
// Never reads file contents and never uses the names in the messages of the system. One
// thread calls watch() and wait(). Any thread may call wake().
class Watcher {
public:
    // Throws Error or std::system_error when the system has no resources.
    Watcher();
    ~Watcher();
    Watcher(const Watcher&) = delete;
    Watcher& operator=(const Watcher&) = delete;
    Watcher(Watcher&&) = delete;
    Watcher& operator=(Watcher&&) = delete;

    // Replaces the watched files. Files and folders that do not exist or that are reached
    // through a link are skipped until the next call. O(files) when nothing was replaced.
    void watch(const std::vector<std::filesystem::path>& files);

    // Returns early after wake() or, when `changes` is set, after a possible change. Both
    // stay pending until a call reports them.
    [[nodiscard]] Wake wait(std::chrono::milliseconds limit, bool changes = true);

    void wake() noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace aum
