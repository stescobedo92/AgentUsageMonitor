#include "ui/report.h"
#include "collectors/readers.h"

#include <chrono>
#include <ctime>
#include <utility>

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
    char time[12]{};
    std::strftime(time, sizeof time, "%H:%M:%S", &local);
    return time;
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

Report buildReport(const Locations& locations) {
    Report result;
    result.updated = localTime();
    std::size_t executables = 0;
    std::size_t measured = 0;
    for (const auto& agent : detectAgents(locations)) {
        const auto usage = readUsage(agent);
        executables += agent.executableFound;
        measured += !usage.metrics.empty();
        result.sections.push_back(present(agent, usage));
    }
    if (result.sections.empty()) {
        result.summary = "No agents or compatible data found on this device.";
    } else {
        result.summary = std::to_string(executables) + (executables == 1 ? " executable detected" : " executables detected") +
                         "    ·    " + std::to_string(measured) + (measured == 1 ? " source with data" : " sources with data") +
                         "    ·    " + result.updated;
    }
    return result;
}

bool Refresh::start() {
    if (task_.valid()) {
        return false;
    }
    try {
        task_ = std::async(std::launch::async, [] { return buildReport(localLocations()); });
        return true;
    } catch (const std::system_error&) {
        return false;
    }
}

std::optional<Report> Refresh::poll() {
    if (!task_.valid() || task_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return std::nullopt;
    }
    try {
        return task_.get();
    } catch (...) {
        return Report{"Unable to finish reading local data.", {}, {}};
    }
}

} // namespace aum
