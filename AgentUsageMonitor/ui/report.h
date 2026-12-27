#pragma once

#include "collectors/detection.h"

#include <future>
#include <optional>

namespace aum {

// Only presentation-ready data crosses the worker/UI boundary.
struct Row {
    std::string metric;
    std::string amount;
    std::string unit;
    bool primary = false;
};

struct Section {
    std::string name;
    std::string source;
    std::vector<Row> rows;
    bool partial = false;
    bool executableFound = true;
    [[nodiscard]] std::string heading(bool compact = false) const;
    [[nodiscard]] std::string note() const;
};

struct Report {
    std::string summary;
    std::vector<Section> sections;
    std::string updated;
};

inline constexpr const char* limits =
    "Only counters saved on this device are shown. Some sessions may be missing. Archived threads and "
    "forks may be included. The Claude Code cache may be out of date.\n\n"
    "Partial means some measurements are missing. Default zeros in SQLite are omitted. "
    "Data only means the executable was not found.\n\n"
    "Token categories can overlap. They are shown separately and do not indicate cost or account quota. "
    "The monitor does not query messages, credentials or online services.";

// Reads all sources and may block. Unreadable sources become rows, not errors. A stopped
// report is incomplete. Throws only std::bad_alloc. Thread-safe.
[[nodiscard]] Report buildReport(const Locations& locations, const StopToken& stop = {});

// One background report at a time. Use each object from a single thread. The destructor asks
// a running report to stop and waits for it.
class Refresh {
public:
    using Work = Report (*)(const StopToken&);

    Refresh() noexcept;
    // Runs other work instead. Used by the tests to fail or to wait on purpose.
    explicit Refresh(Work work) noexcept : work_(work) {}

    // False when a report is still running or no thread is available. A finished report that
    // nobody collected is dropped, so a failure in the interface cannot block later ones.
    // Strong guarantee.
    [[nodiscard]] bool start();
    // Asks a running report to stop, waits for it and drops it. For programs that end without
    // destroying their objects.
    void stop() noexcept;
    // Never blocks. Returns each finished report once. A failed one explains what to do. O(1).
    [[nodiscard]] std::optional<Report> poll();

private:
    [[nodiscard]] bool finished() const;

    Work work_;
    std::future<Report> result_;
    Worker worker_;
};

} // namespace aum
