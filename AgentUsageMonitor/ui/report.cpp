#include "ui/report.h"

#include <algorithm>
#include <array>
#include <ctime>

namespace aum {
namespace {
std::string localTime() {
    const auto now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::array<char, 12> time{};
    return {time.data(), std::strftime(time.data(), time.size(), "%H:%M:%S", &local)};
}

Section present(const Agent& agent, const Usage& usage) {
    Section section{std::string(agentInfo(agent.id).name), std::string(agent.source), {},
                    usage.status == Status::partial, agent.executableFound};
    if (!usage.asOf.empty()) {
        section.source += "  ·  " + usage.asOf;
    }
    for (const auto& [kind, amount] : usage.metrics) {
        const bool primary = kind == Metric::total || kind == Metric::input || kind == Metric::output;
        section.rows.push_back({std::string(label(kind)), formatNumber(amount), std::string(unit(kind, amount)), primary});
    }
    if (section.rows.empty()) {
        section.rows.push_back({std::string(description(usage.status)), "Unavailable", {}});
    }
    return section;
}
} // namespace

std::string Section::note() const {
    if (!executableFound) {
        return partial ? "Data only · Partial" : "Data only";
    }
    return partial ? "Partial" : "";
}

std::string Section::heading(bool compact) const {
    std::string title = name;
    if (!compact && !source.empty()) {
        title += "  ·  " + source;
    }
    if (auto status = note(); !status.empty()) {
        title += "  ·  " + status;
    }
    return title;
}

Report present(const std::vector<Reading>& readings) {
    Report result;
    result.updated = localTime();
    std::size_t executables = 0;
    std::size_t measured = 0;
    result.sections.reserve(readings.size());
    for (const auto& reading : readings) {
        executables += reading.agent.executableFound;
        measured += !reading.usage.metrics.empty();
        result.sections.push_back(present(reading.agent, reading.usage));
    }
    if (result.sections.empty()) {
        result.summary = "No agents or compatible data found on this device.";
    } else {
        result.summary = "Cumulative usage: " + std::to_string(executables) + (executables == 1 ? " executable detected" : " executables detected") +
                         "    ·    " + std::to_string(measured) + (measured == 1 ? " source with data" : " sources with data") +
                         "    ·    " + result.updated;
    }
    return result;
}

Report buildReport(const Locations& locations, const StopToken& stop) {
    return present(Collector(locations).read(true, stop));
}

bool sameLayout(const Section& a, const Section& b) {
    return a.name == b.name && a.source == b.source && a.note() == b.note() &&
           std::ranges::equal(a.rows, b.rows, [](const Row& x, const Row& y) {
               // Rows without a unit explain why there is no number.
               return x.metric == y.metric && x.primary == y.primary && x.unit.empty() == y.unit.empty() &&
                      (!x.unit.empty() || x.amount == y.amount);
           });
}

bool sameLayout(const Report& a, const Report& b) {
    return std::ranges::equal(a.sections, b.sections,
                              [](const Section& x, const Section& y) { return sameLayout(x, y); });
}

} // namespace aum
