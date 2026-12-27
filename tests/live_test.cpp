#include "fixture.h"
#include "processes.h"
#include "ui/live.h"

#include <functional>
#include <stdexcept>

namespace aum::test {
namespace {
using namespace std::chrono_literals;

constexpr LivePace fast{5ms, 10ms, 0};

AgentInstance instance(std::uint32_t id, AgentId agent, Confidence confidence, std::chrono::seconds age = 0s,
                       std::uint32_t processes = 1) {
    return {{id, id}, 1, agent, confidence, RunState::running, processes, age, true};
}

TEST(LiveView, DescribesEachKindOfProgram) {
    auto undated = instance(9, AgentId::claude, Confidence::unknown);
    undated.ageKnown = false;
    auto hidden = instance(8, AgentId::codex, Confidence::unknown, 1min);
    hidden.located = false;
    const auto report = present({{undated, hidden,
                                  instance(5, AgentId::openCode, Confidence::probable, 59s),
                                  instance(7, AgentId::claude, Confidence::confirmed, 2h + 5min + 59s, 3)}, true});
    EXPECT_EQ(report.summary, "2 agents running  ·  2 unidentified programs");
    EXPECT_EQ(report.rows, (std::vector<LiveRow>{
        {"Claude Code", "Claude Code", "PID 7  ·  3 processes", "2 h 5 min", "Confirmed"},
        {"OpenCode", "OpenCode", "PID 5", "less than 1 min", "Probable"},
        {"", "Program named \"codex\"", "PID 8  ·  location not readable", "1 min", "Not identified"},
        {"", "Program named \"claude\"", "PID 9  ·  unknown location", "", "Not identified"}}));
    EXPECT_TRUE(report.notices.empty());
}

TEST(LiveView, FormatsTheRunningTime) {
    const std::vector<std::pair<std::chrono::seconds, std::string>> cases{
        {0s, "less than 1 min"}, {60s, "1 min"}, {59min + 59s, "59 min"}, {1h, "1 h 0 min"},
        {23h + 59min, "23 h 59 min"}, {24h, "1 d 0 h"}, {24h * 400 + 3h + 1min, "400 d 3 h"}};
    for (const auto& [age, text] : cases) {
        EXPECT_EQ(present({{instance(1, AgentId::codex, Confidence::confirmed, age)}, true}).rows.front().uptime, text);
    }
}

TEST(LiveView, SaysWhenNothingOrNotEverythingIsShown) {
    EXPECT_EQ(present(RunningAgents{}).summary, "No agents are running");
    EXPECT_TRUE(present(RunningAgents{}).rows.empty());
    EXPECT_EQ(present({{}, false}).notices, (std::vector<std::string>{"Partial: too many programs are running"}));
    RunningAgents many;
    for (std::uint32_t id = 1; id <= 150; ++id) many.instances.push_back(instance(id, AgentId::codex, Confidence::confirmed));
    const auto report = present(many);
    EXPECT_EQ(report.rows.size(), maximumLiveRows);
    EXPECT_EQ(report.summary, "150 agents running");
    EXPECT_EQ(report.notices, (std::vector<std::string>{"Only 100 are shown"}));
    // Every list shows the notices, also where the heading is short.
    const auto rows = withAgents({}, report).sections[0].rows;
    ASSERT_EQ(rows.size(), maximumLiveRows + 1);
    EXPECT_EQ(rows.front().metric, "Only 100 are shown");
}

TEST(LiveView, BecomesTheFirstSectionOfAList) {
    const Report usage{"numbers", {Section{"Codex", "local", {{"Total", "1", "tokens", true}}}}, "10:00"};
    const auto live = present({{instance(7, AgentId::claude, Confidence::confirmed, 5min, 2)}, true});
    const auto both = withAgents(usage, live);
    EXPECT_EQ(both.summary, "numbers");
    ASSERT_EQ(both.sections.size(), 2u);
    EXPECT_EQ(both.sections[0].heading(), "Live agents  ·  1 agent running");
    EXPECT_EQ(both.sections[0].heading(true), "Live agents");
    EXPECT_EQ(both.sections[0].rows, (std::vector<Row>{{"Claude Code  ·  PID 7  ·  2 processes", "5 min", "Confirmed", false}}));
    EXPECT_TRUE(both.sections[0].live);
    EXPECT_EQ(both.sections[1], usage.sections[0]);
    // Only the time changed, so the rows stay.
    EXPECT_TRUE(sameLayout(both, withAgents(usage, present({{instance(7, AgentId::claude, Confidence::confirmed, 6min, 2)}, true}))));
    EXPECT_FALSE(sameLayout(both, withAgents(usage, present(RunningAgents{}))));
    EXPECT_EQ(withAgents(usage, present(RunningAgents{})).sections[0].rows, (std::vector<Row>{{"No agents are running", {}, {}, false}}));
}

std::optional<LiveReport> waitFor(LiveAgents& live) {
    for (int i = 0; i < 1000; ++i) {
        if (auto report = live.take()) return report;
        std::this_thread::sleep_for(5ms);
    }
    return std::nullopt;
}

// Counts how often the list is read.
class CountedTable final : public ProcessTable {
public:
    CountedTable(std::atomic<int>& lists, std::function<std::vector<Program>()> programs)
        : lists_(lists), programs_(std::move(programs)) {}
    ProcessList list(const StopToken& stop) override {
        ++lists_;
        table_.programs = programs_();
        return table_.list(stop);
    }
    ProcessDetails details(const ProcessEntry& entry, const ProcessList& list, Detail wanted) override {
        return table_.details(entry, list, wanted);
    }

private:
    std::atomic<int>& lists_;
    std::function<std::vector<Program>()> programs_;
    FixedTable table_;
};

TEST(LiveAgents, LooksOnlyWhileAWindowIsVisible) {
    std::atomic<int> lists = 0, notified = 0, created = 0;
    LiveAgents live([&] { ++notified; }, [&] {
        ++created;
        return AgentFinder(std::make_unique<CountedTable>(lists, [] { return std::vector{claude(10, 1, 100)}; }), knownFolders());
    }, fast);
    live.show(false);
    std::this_thread::sleep_for(30ms);
    EXPECT_EQ(lists, 0);
    EXPECT_FALSE(live.take());

    live.show(true);
    live.show(true);
    const auto first = waitFor(live);
    ASSERT_TRUE(first);
    EXPECT_EQ(first->summary, "1 agent running");
    while (lists < 5) std::this_thread::sleep_for(1ms);
    // The same programs are reported only once.
    EXPECT_EQ(notified, 1);
    EXPECT_FALSE(live.take());

    live.show(false);
    std::this_thread::sleep_for(50ms);
    const int before = lists;
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(lists, before);
    live.show(true);
    while (lists == before) std::this_thread::sleep_for(1ms);
    live.stop();
    EXPECT_EQ(created, 2);
    // Windows can still change while the app ends.
    const int stopped = lists;
    live.show(false);
    live.show(true);
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(lists, stopped);
}

TEST(LiveAgents, ReportsStartsAndEnds) {
    std::atomic<int> lists = 0;
    std::atomic<bool> second = false;
    LiveAgents live([] {}, [&] {
        return AgentFinder(std::make_unique<CountedTable>(lists, [&] {
            std::vector programs{claude(10, 1, 100)};
            if (second) programs.push_back(claude(20, 1, 200));
            return programs;
        }), knownFolders());
    }, fast);
    live.show(true);
    ASSERT_EQ(waitFor(live)->rows.size(), 1u);
    second = true;
    ASSERT_EQ(waitFor(live)->rows.size(), 2u);
    second = false;
    ASSERT_EQ(waitFor(live)->rows.size(), 1u);
}

TEST(LiveAgents, AFailureIsExplainedOnceAndRetried) {
    std::atomic<int> attempts = 0, notified = 0;
    std::atomic<bool> broken = true;
    std::atomic<int> lists = 0;
    LiveAgents live([&] { ++notified; }, [&] {
        ++attempts;
        if (broken) throw std::system_error(std::make_error_code(std::errc::permission_denied), "private detail");
        return AgentFinder(std::make_unique<CountedTable>(lists, [] { return std::vector<Program>{}; }), knownFolders());
    }, fast);
    live.show(true);
    const auto failed = waitFor(live);
    ASSERT_TRUE(failed);
    EXPECT_EQ(failed->summary, "Unavailable: the running programs could not be listed");
    while (attempts < 4) std::this_thread::sleep_for(1ms);
    EXPECT_EQ(notified, 1);
    broken = false;
    const auto worked = waitFor(live);
    ASSERT_TRUE(worked);
    EXPECT_EQ(worked->summary, "No agents are running");
}

TEST(LiveAgents, ExpensiveSearchesAreRare) {
    std::atomic<int> lists = 0;
    LiveAgents live([] {}, [&] {
        return AgentFinder(std::make_unique<CountedTable>(lists, [] {
            // Longer than the resolution of the clock.
            for (const auto begin = processorTime(); processorTime() - begin < 40ms;) {}
            return std::vector<Program>{};
        }), knownFolders());
    }, {1ms, 1ms, 1000});
    live.show(true);
    ASSERT_TRUE(waitFor(live));
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(lists, 1);
}

TEST(LiveAgents, StopDoesNotWaitForTheNextSearch) {
    std::atomic<int> lists = 0;
    LiveAgents live([] {}, [&] {
        return AgentFinder(std::make_unique<CountedTable>(lists, [] { return std::vector<Program>{}; }), knownFolders());
    }, {1h, 1h, 0});
    live.show(true);
    ASSERT_TRUE(waitFor(live));
    const auto begin = std::chrono::steady_clock::now();
    live.stop();
    EXPECT_LT(std::chrono::steady_clock::now() - begin, 5s);
}

} // namespace
} // namespace aum::test
