#include "ui/report.h"
#include "collectors/readers.h"
#include "platform/error.h"

#include <array>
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

Report buildReport(const Locations& locations, const StopToken& stop) {
    Report result;
    result.updated = localTime();
    std::size_t executables = 0;
    std::size_t measured = 0;
    for (const auto& agent : detectAgents(locations, stop)) {
        if (stop.stop_requested()) break;
        const auto usage = readUsage(agent, stop);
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

Refresh::Refresh() noexcept
    : work_([](const StopToken& stop) { return buildReport(localLocations(), stop); }) {}

bool Refresh::start() {
    if (result_.valid() && !finished()) {
        return false;
    }
    std::packaged_task<Report(StopToken)> task(work_);
    auto result = task.get_future();
    try {
        worker_ = Worker(std::move(task));
    } catch (const std::system_error&) {
        logFailure("start reading");
        return false;
    }
    result_ = std::move(result);
    return true;
}

void Refresh::stop() noexcept {
    worker_ = {};
    result_ = {};
}

bool Refresh::finished() const {
    return result_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

std::optional<Report> Refresh::poll() {
    if (!result_.valid() || !finished()) {
        return std::nullopt;
    }
    // This is the boundary of the worker thread, so nothing may pass.
    try {
        return result_.get();
    } catch (...) {
        logFailure("read local data");
        return Report{"Unable to finish reading local data. Try refreshing.", {}, {}};
    }
}

} // namespace aum
