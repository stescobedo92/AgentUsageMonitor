#include "ui/updates.h"
#include "collectors/collector.h"
#include "platform/error.h"

#include <algorithm>
#include <utility>

namespace aum {
namespace {
using Clock = std::chrono::steady_clock;

class LocalReports final : public ReportSource {
public:
    explicit LocalReports(Locations locations) : collector_(std::move(locations)) {}
    Report read(bool everything, const StopToken& stop) override {
        return present(collector_.read(everything, stop));
    }
    [[nodiscard]] std::vector<std::filesystem::path> files() const override { return collector_.files(); }

private:
    Collector collector_;
};
} // namespace

std::unique_ptr<ReportSource> localReports(Locations locations) {
    return std::make_unique<LocalReports>(std::move(locations));
}

Updates::Updates(std::function<void()> notify) : Updates(std::move(notify), localReports(localLocations())) {}

Updates::Updates(std::function<void()> notify, std::unique_ptr<ReportSource> source, Pace pace)
    : notify_(std::move(notify)), source_(std::move(source)), pace_(pace) {}

Updates::~Updates() { stop(); }

bool Updates::request(bool everything) {
    {
        const std::scoped_lock lock(mutex_);
        request_ = std::max(request_, everything ? Request::everything : Request::changes);
    }
    if (running_) {
        watcher_.wake();
        return true;
    }
    try {
        worker_ = Worker([this](const StopToken& stop) { run(stop); });
        running_ = true;
    } catch (const std::system_error&) {
        logFailure("start reading");
    }
    return running_;
}

std::optional<Report> Updates::take() {
    const std::scoped_lock lock(mutex_);
    if (std::exchange(failed_, false)) {
        return Report{"Unable to finish reading local data. Try refreshing.", {}, {}};
    }
    return std::exchange(latest_, std::nullopt);
}

void Updates::stop() noexcept {
    worker_.request_stop();
    watcher_.wake();
    worker_ = {};
    running_ = false;
}

void Updates::publish(std::optional<Report> report) {
    {
        const std::scoped_lock lock(mutex_);
        failed_ = !report;
        latest_ = std::move(report);
    }
    notify_();
}

bool Updates::check(Request request, const StopToken& stop) {
    // First, so that a change during the read causes another check.
    watcher_.watch(source_->files());
    auto report = source_->read(request == Request::everything, stop);
    if (stop.stop_requested()) return false;
    const bool changed = shown_ != report.sections;
    if (changed) shown_ = report.sections;
    if (changed || request != Request::none) publish(std::move(report));
    return changed;
}

void Updates::pause(Clock::time_point begin, std::chrono::nanoseconds work, Pace::Time& delay) {
    const auto elapsed = std::chrono::ceil<Pace::Time>(Clock::now() - begin);
    // Expensive sources are read less often, but never less than at the longest pause.
    const auto rest = std::max(pace_.shortest - elapsed,
                               std::min(std::chrono::ceil<Pace::Time>(work * pace_.rest), pace_.longest));
    const auto wake = watcher_.wait(std::max(delay, rest));
    if (wake == Wake::timeout) return;
    // Both announce more activity, so the next checks follow quickly.
    delay = Pace::Time::zero();
    if (wake == Wake::request) return;
    const auto waited = std::chrono::ceil<Pace::Time>(Clock::now() - begin) - elapsed;
    static_cast<void>(watcher_.wait(std::max(pace_.burst, rest - waited), false));
}

void Updates::run(const StopToken& stop) {
    auto delay = pace_.first;
    while (!stop.stop_requested()) {
        const auto begin = Clock::now();
        const auto used = processorTime();
        const auto wanted = [this] {
            const std::scoped_lock lock(mutex_);
            return std::exchange(request_, Request::none);
        }();
        delay = std::clamp(delay * 2, pace_.first, pace_.longest);
        contain("read local data", [&] {
            if (check(wanted, stop)) delay = pace_.first;
        }, [&] {
            shown_.reset();
            publish(std::nullopt);
        });
        if (stop.stop_requested()) return;
        contain("wait for changes", [&] { pause(begin, processorTime() - used, delay); },
                [&] { std::this_thread::sleep_for(pace_.shortest); });
    }
}

} // namespace aum
