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
    std::string heading(bool compact = false) const;
    std::string note() const;
};

struct Report {
    std::string summary;
    std::vector<Section> sections;
    std::string updated;
};

inline constexpr char limits[] =
    "Only counters saved on this device are shown. Some sessions may be missing. Archived threads and "
    "forks may be included. The Claude Code cache may be out of date.\n\n"
    "Partial means some measurements are missing. Default zeros in SQLite are omitted. "
    "Data only means the executable was not found.\n\n"
    "Token categories can overlap. They are shown separately and do not indicate cost or account quota. "
    "The monitor does not query messages, credentials or online services.";

// Reads all sources and may block. Unreadable sources become rows, not errors. Thread-safe.
Report buildReport(const Locations& locations);

// One background report at a time. Use each object from a single thread.
class Refresh {
public:
    // False when a report is already running or no thread is available.
    bool start();
    // Never blocks. Returns each finished report once. O(1).
    std::optional<Report> poll();

private:
    std::future<Report> task_;
};

} // namespace aum
