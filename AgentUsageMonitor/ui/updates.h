#pragma once

#include "platform/watcher.h"
#include "platform/worker.h"
#include "ui/report.h"

#include <functional>
#include <mutex>

namespace aum {

// Where the reports come from. Called on the background thread only.
class ReportSource {
public:
    ReportSource() = default;
    ReportSource(const ReportSource&) = delete;
    ReportSource& operator=(const ReportSource&) = delete;
    ReportSource(ReportSource&&) = delete;
    ReportSource& operator=(ReportSource&&) = delete;
    virtual ~ReportSource() = default;
    // Ignores remembered results when `everything` is set.
    [[nodiscard]] virtual Report read(bool everything, const StopToken& stop) = 0;
    [[nodiscard]] virtual std::vector<std::filesystem::path> files() const = 0;
};

[[nodiscard]] std::unique_ptr<ReportSource> localReports(Locations locations);

// Limits how often the background thread looks at the sources.
struct Pace {
    using Time = std::chrono::milliseconds;
    Time burst{250};       // Joins changes that arrive together
    Time shortest{1000};   // Between the starts of two automatic checks
    Time first{2000};      // Until the check after a change. Doubles while nothing changes.
    Time longest{30000};   // Limit of the doubling
    int rest = 50;         // Idle time per unit of processor time, so at most 2% of one processor
};

// Keeps a report current on one background thread. It reads on request and after a source
// changed, and tells the interface only about new content. Use from the interface thread.
class Updates {
public:
    // `notify` runs on the background thread. It must only ask the interface thread to call
    // take(). It must not throw or wait.
    explicit Updates(std::function<void()> notify);
    Updates(std::function<void()> notify, std::unique_ptr<ReportSource> source, Pace pace = {});
    // Like stop().
    ~Updates();
    Updates(const Updates&) = delete;
    Updates& operator=(const Updates&) = delete;
    Updates(Updates&&) = delete;
    Updates& operator=(Updates&&) = delete;

    // Asks for a report, which always arrives, also when nothing changed. The first request
    // starts the thread. False when that is not possible. Never blocks.
    [[nodiscard]] bool request(bool everything);

    // Returns the newest report once. A failed one explains what to do. Never waits for a
    // read. O(1).
    [[nodiscard]] std::optional<Report> take();

    // Ends a running read early and waits for the thread. Needed when a program ends without
    // destroying its objects.
    void stop() noexcept;

private:
    enum class Request : std::uint8_t { none, changes, everything };

    void run(const StopToken& stop);
    // Returns whether the content differs from the last report.
    bool check(Request request, const StopToken& stop);
    void publish(std::optional<Report> report);
    // `work` is the processor time of the last check, which began at `begin`.
    void pause(std::chrono::steady_clock::time_point begin, std::chrono::nanoseconds work, Pace::Time& delay);

    std::function<void()> notify_;
    std::unique_ptr<ReportSource> source_;
    Pace pace_;
    Watcher watcher_;

    // Used by the background thread only.
    std::optional<std::vector<Section>> shown_;

    // Shared by both threads.
    std::mutex mutex_;
    Request request_ = Request::none;
    std::optional<Report> latest_;
    bool failed_ = false;

    Worker worker_;
    bool running_ = false;
};

} // namespace aum
