#include "ui/live.h"
#include "platform/error.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace aum {
namespace {
constexpr const char* separator = "  ·  ";

std::string counted(std::size_t count, const char* one, const char* many) {
    return std::to_string(count) + (count == 1 ? one : many);
}

// Whole minutes, so the text changes once a minute.
std::string duration(std::chrono::seconds age) {
    const auto minutes = age.count() / 60;
    if (minutes < 1) return "less than 1 min";
    if (minutes < 60) return std::to_string(minutes) + " min";
    const auto hours = minutes / 60;
    if (hours < 24) return std::to_string(hours) + " h " + std::to_string(minutes % 60) + " min";
    return std::to_string(hours / 24) + " d " + std::to_string(hours % 24) + " h";
}

LiveRow present(const AgentInstance& instance) {
    const auto& info = agentInfo(instance.agent);
    LiveRow row;
    // A name alone proves nothing, so such a program never gets the agent's name or icon.
    if (instance.confidence == Confidence::unknown) {
        row.name = "Program named \"" + std::string(info.command) + '"';
        row.badge = "Not identified";
    } else {
        row.agent = row.name = info.name;
        row.badge = instance.confidence == Confidence::confirmed ? "Confirmed" : "Probable";
    }
    row.detail = "PID " + std::to_string(instance.key.id);
    if (instance.processes > 1) row.detail += separator + std::to_string(instance.processes) + " processes";
    if (instance.confidence == Confidence::unknown) {
        row.detail += separator + std::string(instance.located ? "unknown location" : "location not readable");
    }
    if (instance.ageKnown) row.uptime = duration(instance.age);
    return row;
}
} // namespace

LiveReport present(const RunningAgents& agents) {
    auto instances = agents.instances;
    std::ranges::sort(instances, {}, [](const AgentInstance& instance) {
        return std::tuple(instance.confidence == Confidence::unknown, instance.agent, instance.key.created, instance.key.id);
    });
    const auto unknown = static_cast<std::size_t>(
        std::ranges::count(instances, Confidence::unknown, &AgentInstance::confidence));
    const auto known = instances.size() - unknown;
    LiveReport report;
    report.summary = known == 0 ? "No agents are running" : counted(known, " agent running", " agents running");
    if (unknown > 0) report.summary += separator + counted(unknown, " unidentified program", " unidentified programs");
    if (!agents.complete) report.notices.emplace_back("Partial: too many programs are running");
    if (instances.size() > maximumLiveRows) {
        report.notices.push_back("Only " + std::to_string(maximumLiveRows) + " are shown");
        instances.resize(maximumLiveRows);
    }
    // Pictures for the documentation use this limit.
    if (testRoot()) report.notices.emplace_back("Test mode: other programs are hidden");
    report.rows.reserve(instances.size());
    for (const auto& instance : instances) report.rows.push_back(present(instance));
    return report;
}

Report withAgents(Report usage, const LiveReport& live) {
    Section section{"Live agents", live.summary, {}, false, true, true};
    // First, so that a long list does not hide them.
    for (const auto& notice : live.notices) section.rows.push_back({notice, {}, {}, false});
    for (const auto& row : live.rows) {
        section.rows.push_back({row.name + separator + row.detail, row.uptime.empty() ? "Unavailable" : row.uptime,
                                row.badge, false});
    }
    if (live.rows.empty()) section.rows.push_back({live.summary, {}, {}, false});
    usage.sections.insert(usage.sections.begin(), std::move(section));
    return usage;
}

LiveAgents::LiveAgents(std::function<void()> notify)
    // The environment is read here, because it belongs to the interface thread.
    : LiveAgents(std::move(notify), [folders = localInstallFolders()] { return localAgentFinder(folders); }) {}

LiveAgents::LiveAgents(std::function<void()> notify, std::function<AgentFinder()> create, LivePace pace)
    : notify_(std::move(notify)), create_(std::move(create)), pace_(pace) {}

LiveAgents::~LiveAgents() { stop(); }

void LiveAgents::show(bool visible) {
    if (stopped_) return;
    {
        const std::scoped_lock lock(mutex_);
        if (visible_ == visible && running_) return;
        visible_ = visible;
    }
    if (running_) {
        changed_.notify_one();
        return;
    }
    if (!visible) return;
    try {
        worker_ = Worker([this](const StopToken& stop) { run(stop); });
        running_ = true;
    } catch (const std::system_error&) {
        logFailure("start looking for agents");
        fail();
    }
}

std::optional<LiveReport> LiveAgents::take() {
    const std::scoped_lock lock(mutex_);
    if (std::exchange(failed_, false)) return LiveReport{"Unavailable: the running programs could not be listed", {}, {}};
    return std::exchange(latest_, std::nullopt);
}

void LiveAgents::stop() noexcept {
    {
        // Between the check and the wait of the thread, a request would go unnoticed.
        const std::scoped_lock lock(mutex_);
        worker_.request_stop();
    }
    changed_.notify_one();
    worker_ = {};
    running_ = false;
    stopped_ = true;
}

void LiveAgents::publish(LiveReport report) {
    if (shown_ == report) return;
    shown_ = report;
    {
        const std::scoped_lock lock(mutex_);
        failed_ = false;
        latest_ = std::move(report);
    }
    notify_();
}

void LiveAgents::fail() {
    {
        const std::scoped_lock lock(mutex_);
        latest_.reset();
        failed_ = true;
    }
    notify_();
}

void LiveAgents::run(const StopToken& stop) {
    std::optional<AgentFinder> finder;
    std::vector<AgentInstance> before;
    auto delay = pace_.first;
    bool failing = false;
    std::unique_lock lock(mutex_);
    while (!stop.stop_requested()) {
        if (!visible_) {
            finder.reset();
            changed_.wait(lock, [&] { return visible_ || stop.stop_requested(); });
            delay = pace_.first;
            continue;
        }
        lock.unlock();
        const auto used = processorTime();
        bool changed = false;
        contain("find running agents", [&] {
            if (!finder) finder.emplace(create_());
            auto found = finder->find(stop);
            if (stop.stop_requested()) return;
            const auto changes = compare(before, found.instances);
            changed = !changes.started.empty() || !changes.ended.empty();
            publish(present(found));
            before = std::move(found.instances);
            failing = false;
        }, [&] {
            finder.reset();
            shown_.reset();
            if (!std::exchange(failing, true)) fail();
        });
        const auto rest = std::chrono::ceil<LivePace::Time>((processorTime() - used) * pace_.rest);
        delay = changed ? pace_.first : std::min(delay * 2, pace_.longest);
        lock.lock();
        changed_.wait_for(lock, std::max(delay, rest), [&] { return !visible_ || stop.stop_requested(); });
    }
}

} // namespace aum
