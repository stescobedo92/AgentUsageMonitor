#pragma once

#include "collectors/collector.h"

namespace aum {

// Only presentation-ready data crosses the worker/UI boundary.
struct Row {
    std::string metric;
    std::string amount;
    std::string unit;
    bool primary = false;
    bool operator==(const Row&) const = default;
};

struct Section {
    std::string name;
    std::string source;
    std::vector<Row> rows;
    bool partial = false;
    bool executableFound = true;
    bool live = false; // Running agents instead of saved numbers
    [[nodiscard]] std::string heading(bool compact = false) const;
    [[nodiscard]] std::string note() const;
    bool operator==(const Section&) const = default;
};

struct Report {
    std::string summary;
    std::vector<Section> sections;
    std::string updated;
};

inline constexpr const char* limits =
    "Live agents are programs with the name of an agent. Confirmed means the program runs from a known "
    "install location. Probable means your command starts it, or its folder looks like the agent's package. "
    "Not identified means only the name matches, so it can be any program. Gemini CLI and Aider run inside "
    "Node.js and Python, so they can be missing or not identified. The monitor never reads command lines, "
    "window titles or memory.\n\n"
    "Only counters saved on this device are shown. Some sessions may be missing. Archived threads and "
    "forks may be included. The Claude Code cache may be out of date.\n\n"
    "Partial means some measurements are missing. Default zeros in SQLite are omitted. "
    "Data only means the executable was not found.\n\n"
    "Token categories can overlap. They are shown separately and do not indicate cost or account quota. "
    "The monitor does not query messages, credentials or online services.";

// Prepares readings for display. Unreadable sources become rows, not errors. O(rows).
// Throws only std::bad_alloc. Thread-safe.
[[nodiscard]] Report present(const std::vector<Reading>& readings);

// Reads all sources and may block. A stopped report is incomplete. Throws only
// std::bad_alloc. Thread-safe.
[[nodiscard]] Report buildReport(const Locations& locations, const StopToken& stop = {});

// True when only amounts and units differ, so an interface can keep its elements and their
// focus. O(rows).
[[nodiscard]] bool sameLayout(const Section& a, const Section& b);
[[nodiscard]] bool sameLayout(const Report& a, const Report& b);

} // namespace aum
