#pragma once

#include "process/agents.h"
#include "ui/report.h"

#include <condition_variable>
#include <functional>
#include <mutex>

namespace aum {

// One line of the live view. Contains only text for display.
struct LiveRow {
    std::string agent;  // Name of an identified agent, for its icon. Empty for other programs.
    std::string name;
    std::string detail; // Identifier and number of processes
    std::string uptime; // Empty when unknown
    std::string badge;
    bool operator==(const LiveRow&) const = default;
};

struct LiveReport {
    std::string summary;
    std::vector<std::string> notices; // What the list does not show. Never hide them.
    std::vector<LiveRow> rows;
    bool operator==(const LiveReport&) const = default;
};

// At most this many programs are shown.
inline constexpr std::size_t maximumLiveRows = 100;

// Identified agents come first. O(n log n). Throws only std::bad_alloc. Thread-safe.
[[nodiscard]] LiveReport present(const RunningAgents& agents);

// The live view as the first section of a usage report, for interfaces that show lists.
// O(rows). Thread-safe.
[[nodiscard]] Report withAgents(Report usage, const LiveReport& live);

struct LivePace {
    using Time = std::chrono::milliseconds;
    Time first{2000};   // Between two searches. Doubles while no agent starts or ends.
    Time longest{6000}; // Limit of the doubling
    int rest = 50;      // Idle time per unit of processor time, so at most 2% of one processor
};

// Looks for running agents on one background thread, but only while a window is visible.
// Use from the interface thread.
class LiveAgents {
public:
    // `notify` runs on the background thread. It must only ask the interface thread to call
    // take(). It must not throw or wait.
    explicit LiveAgents(std::function<void()> notify);
    // `create` runs on the background thread each time a window appears, so new install
    // folders are noticed.
    LiveAgents(std::function<void()> notify, std::function<AgentFinder()> create, LivePace pace = {});
    ~LiveAgents();
    LiveAgents(const LiveAgents&) = delete;
    LiveAgents& operator=(const LiveAgents&) = delete;
    LiveAgents(LiveAgents&&) = delete;
    LiveAgents& operator=(LiveAgents&&) = delete;

    // Starts or pauses the search. Call it after every change, also with the same value.
    // A paused search uses no processor time. Never blocks for a search.
    void show(bool visible);

    // Returns the newest result once. O(1).
    [[nodiscard]] std::optional<LiveReport> take();

    // Ends the search for good and waits for the thread. Needed when a program ends without
    // destroying its objects. A window that changes afterwards starts nothing.
    void stop() noexcept;

private:
    void run(const StopToken& stop);
    void publish(LiveReport report);
    void fail();

    std::function<void()> notify_;
    std::function<AgentFinder()> create_;
    LivePace pace_;

    // Used by the background thread only.
    std::optional<LiveReport> shown_;

    // Shared by both threads.
    std::mutex mutex_;
    std::condition_variable changed_;
    bool visible_ = false;
    bool failed_ = false;
    std::optional<LiveReport> latest_;

    Worker worker_;
    bool running_ = false;
    bool stopped_ = false;
};

} // namespace aum
