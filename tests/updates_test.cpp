#include "fixture.h"
#include "ui/updates.h"

#include <sqlite3.h>

#include <atomic>
#include <functional>
#include <future>

namespace aum::test {
namespace {
using namespace std::chrono_literals;

constexpr Pace fast{1ms, 1ms, 1ms, 5ms, 0};
constexpr Pace eventsOnly{1ms, 1ms, 60s, 60s, 0};

class FakeSource final : public ReportSource {
public:
    using Read = std::function<Report(bool, const StopToken&)>;
    explicit FakeSource(Read read) : read_(std::move(read)) {}
    Report read(bool everything, const StopToken& stop) override { return read_(everything, stop); }
    [[nodiscard]] std::vector<fs::path> files() const override { return {}; }

private:
    Read read_;
};

Report reportOf(int amount) {
    return {"summary", {{"Agent", "", {{"Total", std::to_string(amount), "tokens", true}}}}, "now"};
}

std::optional<Report> waitFor(Updates& updates, std::chrono::milliseconds limit = 10s) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (auto report = updates.take()) return report;
        std::this_thread::sleep_for(1ms);
    }
    return std::nullopt;
}

TEST(LiveUpdates, FailureBecomesASafeMessageAndCanBeRetried) {
    Updates updates([] {}, std::make_unique<FakeSource>([](bool, const StopToken&) -> Report {
        throw std::runtime_error("private detail");
    }), eventsOnly);
    for (int attempt = 0; attempt < 2; ++attempt) {
        ASSERT_TRUE(updates.request(false));
        const auto report = waitFor(updates);
        ASSERT_TRUE(report);
        EXPECT_EQ(report->summary, "Unable to finish reading local data. Try refreshing.");
        EXPECT_TRUE(report->sections.empty());
        EXPECT_FALSE(updates.take());
    }
}

TEST(LiveUpdates, StopEndsARunningReadAndAllowsARestart) {
    std::atomic<int> started = 0;
    std::atomic<int> stopped = 0;
    Updates updates([] {}, std::make_unique<FakeSource>([&](bool, const StopToken& stop) {
        ++started;
        while (!stop.stop_requested()) std::this_thread::sleep_for(1ms);
        ++stopped;
        return Report{};
    }), fast);
    updates.stop();
    for (int round = 1; round <= 2; ++round) {
        ASSERT_TRUE(updates.request(true));
        while (started < round) std::this_thread::sleep_for(1ms);
        updates.stop();
        EXPECT_EQ(stopped, round);
        EXPECT_FALSE(updates.take());
    }
}

TEST(LiveUpdates, StopDoesNotWaitForTheNextCheck) {
    Updates updates([] {}, std::make_unique<FakeSource>([](bool, const StopToken&) { return reportOf(1); }), eventsOnly);
    ASSERT_TRUE(updates.request(false));
    ASSERT_TRUE(waitFor(updates));
    const auto begin = std::chrono::steady_clock::now();
    updates.stop();
    EXPECT_LT(std::chrono::steady_clock::now() - begin, 10s);
}

TEST(LiveUpdates, OnlyNewContentOrARequestReachesTheInterface) {
    std::atomic<int> amount = 1;
    std::atomic<int> reads = 0;
    std::atomic<int> complete = 0;
    std::atomic<int> notices = 0;
    Updates updates([&] { ++notices; }, std::make_unique<FakeSource>([&](bool everything, const StopToken&) {
        complete += everything;
        ++reads;
        return reportOf(amount);
    }), fast);
    ASSERT_TRUE(updates.request(false));
    ASSERT_TRUE(waitFor(updates));
    const int before = reads;
    while (reads < before + 5) std::this_thread::sleep_for(1ms);
    EXPECT_FALSE(updates.take());
    // The notice follows the report, so it can arrive a moment later.
    const auto noticed = [&](int count) {
        for (int i = 0; i < 5000 && notices < count; ++i) std::this_thread::sleep_for(1ms);
        return notices == count;
    };
    EXPECT_TRUE(noticed(1));

    amount = 2;
    const auto changed = waitFor(updates);
    ASSERT_TRUE(changed);
    EXPECT_EQ(changed->sections[0].rows[0].amount, "2");
    EXPECT_TRUE(noticed(2));

    EXPECT_EQ(complete, 0);
    ASSERT_TRUE(updates.request(true));
    ASSERT_TRUE(waitFor(updates));
    EXPECT_EQ(complete, 1);
    EXPECT_TRUE(noticed(3));
}

TEST(LiveUpdates, TheSameNumbersReturnAfterAFailure) {
    std::atomic<int> reads = 0;
    Updates updates([] {}, std::make_unique<FakeSource>([&](bool, const StopToken&) -> Report {
        if (++reads == 2) throw std::runtime_error("private detail");
        return reportOf(1);
    }), Pace{1ms, 1ms, 50ms, 50ms, 0});
    ASSERT_TRUE(updates.request(false));
    ASSERT_TRUE(waitFor(updates));
    const auto failed = waitFor(updates);
    ASSERT_TRUE(failed);
    EXPECT_TRUE(failed->sections.empty());
    const auto recovered = waitFor(updates);
    ASSERT_TRUE(recovered);
    EXPECT_EQ(recovered->sections, reportOf(1).sections);
}

TEST(LiveUpdates, ExpensiveSourcesAreReadLessOften) {
    // Windows counts processor time in steps of about 16 ms.
    const auto work = [] {
        for (const auto begin = processorTime(); processorTime() - begin < 40ms;) {}
    };
    std::atomic<int> reads = 0;
    const auto source = [&] {
        return std::make_unique<FakeSource>([&](bool, const StopToken&) {
            work();
            return reportOf(++reads);
        });
    };
    {
        Updates updates([] {}, source(), Pace{1ms, 1ms, 1ms, 10min, 50});
        ASSERT_TRUE(updates.request(false));
        // At least 50 times 24 ms of rest follow each read.
        std::this_thread::sleep_for(1s);
        EXPECT_EQ(reads, 1);
    }
    // The longest pause also limits this rest.
    reads = 0;
    Updates updates([] {}, source(), Pace{1ms, 1ms, 1ms, 100ms, 1'000'000});
    ASSERT_TRUE(updates.request(false));
    for (int i = 0; i < 10'000 && reads < 3; ++i) std::this_thread::sleep_for(1ms);
    EXPECT_GE(reads, 3);
}

TEST(LiveUpdates, WaitingIsNotCountedAsWork) {
    std::atomic<int> reads = 0;
    Updates updates([] {}, std::make_unique<FakeSource>([&](bool, const StopToken&) {
        std::this_thread::sleep_for(300ms);
        return reportOf(++reads);
    }), Pace{1ms, 1ms, 1ms, 10min, 1000});
    ASSERT_TRUE(updates.request(false));
    for (int i = 0; i < 20'000 && reads < 2; ++i) std::this_thread::sleep_for(1ms);
    // With this source, resting after the waiting time would take five minutes.
    EXPECT_GE(reads, 2);
}

class LiveFiles : public TemporaryDirectory {
protected:
    // Watches one file and calls `read` instead of reading it.
    class WatchedSource final : public ReportSource {
    public:
        WatchedSource(fs::path file, std::function<Report()> read) : file_(std::move(file)), read_(std::move(read)) {}
        Report read(bool, const StopToken&) override { return read_(); }
        [[nodiscard]] std::vector<fs::path> files() const override { return {file_}; }

    private:
        fs::path file_;
        std::function<Report()> read_;
    };
    // The real reader without any file to watch.
    class UnwatchedSource final : public ReportSource {
    public:
        explicit UnwatchedSource(Locations locations) : reports_(localReports(std::move(locations))) {}
        Report read(bool everything, const StopToken& stop) override { return reports_->read(everything, stop); }
        [[nodiscard]] std::vector<fs::path> files() const override { return {}; }

    private:
        std::unique_ptr<ReportSource> reports_;
    };
};

TEST_F(LiveFiles, AChangeDuringAReadCausesAnotherOne) {
    const auto file = directory / "counters";
    write(file, "x");
    std::atomic<int> reads = 0;
    Updates updates([] {}, std::make_unique<WatchedSource>(file, [&] {
        if (++reads == 1) write(file, "changed");
        return reportOf(reads);
    }), eventsOnly);
    ASSERT_TRUE(updates.request(false));
    for (int i = 0; i < 10'000 && reads < 2; ++i) std::this_thread::sleep_for(1ms);
    EXPECT_GE(reads, 2);
}

TEST_F(LiveFiles, ChangesThatArriveTogetherAreReadTogether) {
    const auto file = directory / "counters";
    write(file, "x");
    std::atomic<int> reads = 0;
    Updates updates([] {}, std::make_unique<WatchedSource>(file, [&] { return reportOf(++reads); }),
                    Pace{500ms, 1ms, 60s, 60s, 0});
    ASSERT_TRUE(updates.request(false));
    ASSERT_TRUE(waitFor(updates));
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) {
        write(file, std::to_string(i));
        std::this_thread::sleep_for(5ms);
    }
    ASSERT_TRUE(waitFor(updates));
    std::this_thread::sleep_for(600ms);
    // One more than the full periods, also when this computer is slow.
    EXPECT_LE(reads - 1, 1 + (std::chrono::steady_clock::now() - begin) / 500ms);
}

TEST_F(LiveFiles, AWrittenCounterAppearsWithoutARequest) {
    const auto file = directory / "stats-cache.json";
    write(file, R"({"modelUsage":{"m":{"inputTokens":1,"outputTokens":1}}})");
    // The regular checks are too slow for this test, so only an event can help.
    Updates updates([] {}, localReports({{}, {}, directory, {}}), eventsOnly);
    ASSERT_TRUE(updates.request(false));
    ASSERT_TRUE(waitFor(updates));
    write(file, R"({"modelUsage":{"m":{"inputTokens":7,"outputTokens":1}}})");
    std::optional<Report> report;
    // The first event can arrive while the file is still empty.
    do {
        report = waitFor(updates);
        ASSERT_TRUE(report);
        ASSERT_EQ(report->sections.size(), 1u);
    } while (report->sections[0].rows[0].amount != "7");
}

TEST_F(LiveFiles, AnOpenDatabaseIsNoticedByTheRegularChecks) {
    sqlite3* raw = nullptr;
    const auto path = (directory / "state_5.sqlite").u8string();
    ASSERT_EQ(sqlite3_open(reinterpret_cast<const char*>(path.c_str()), &raw), SQLITE_OK);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    const auto run = [raw](const char* sql) { return sqlite3_exec(raw, sql, nullptr, nullptr, nullptr); };
    ASSERT_EQ(run("PRAGMA journal_mode=WAL; CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(5);"),
              SQLITE_OK);
    Updates updates([] {}, std::make_unique<UnwatchedSource>(Locations{{}, directory, {}, {}}),
                    Pace{1ms, 1ms, 20ms, 50ms, 0});
    ASSERT_TRUE(updates.request(false));
    ASSERT_TRUE(waitFor(updates));
    for (int total = 6; total < 9; ++total) {
        ASSERT_EQ(run("INSERT INTO threads VALUES(1)"), SQLITE_OK);
        const auto report = waitFor(updates);
        ASSERT_TRUE(report);
        EXPECT_EQ(report->sections[0].rows[0].amount, std::to_string(total));
    }
}

class FileEvents : public TemporaryDirectory {
protected:
    Watcher watcher;
    fs::path file() const { return directory / "folder" / "state_5.sqlite"; }
    void SetUp() override {
        TemporaryDirectory::SetUp();
        fs::create_directory(directory / "folder");
        write(file(), "one");
    }
    // Events of the preparation can still arrive.
    void drain() {
        while (watcher.wait(200ms) != Wake::timeout) {}
    }
};

TEST_F(FileEvents, ReportsRequestsFromAnyThreadAndKeepsThemPending) {
    EXPECT_EQ(watcher.wait(1ms), Wake::timeout);
    watcher.wake();
    watcher.wake();
    EXPECT_EQ(watcher.wait(1min), Wake::request);
    EXPECT_EQ(watcher.wait(1ms), Wake::timeout);
    const auto other = std::async(std::launch::async, [this] {
        std::this_thread::sleep_for(20ms);
        watcher.wake();
    });
    EXPECT_EQ(watcher.wait(1min, false), Wake::request);
}

TEST_F(FileEvents, ReportsWrittenNewAndReplacedFiles) {
    watcher.watch({file()});
    drain();
    write(file(), "two");
    EXPECT_EQ(watcher.wait(100ms, false), Wake::timeout) << "Changes must stay pending";
    EXPECT_EQ(watcher.wait(10s), Wake::change);
    drain();
    write(directory / "folder" / "new", "x");
    EXPECT_EQ(watcher.wait(10s), Wake::change);
    drain();
    fs::rename(directory / "folder" / "new", file());
    EXPECT_EQ(watcher.wait(10s), Wake::change);
    watcher.watch({file()});
    drain();
    write(file(), "three");
    EXPECT_EQ(watcher.wait(10s), Wake::change);
}

TEST_F(FileEvents, FollowsAReplacedFolderAndSkipsAMissingOne) {
    watcher.watch({file(), directory / "missing" / "file"});
    drain();
    // Some file systems give the new folder the identity of the old one.
    for (int i = 0; i < 5; ++i) {
        fs::remove_all(directory / "folder");
        fs::create_directory(directory / "folder");
        write(file(), "again");
        EXPECT_EQ(watcher.wait(10s), Wake::change);
        drain();
        watcher.watch({file()});
        drain();
        write(file(), "more");
        EXPECT_EQ(watcher.wait(10s), Wake::change) << i;
        drain();
    }
    // A folder that moved away keeps its identity but is no longer the right one.
    fs::rename(directory / "folder", directory / "old");
    fs::create_directory(directory / "folder");
    write(file(), "again");
    watcher.watch({file()});
    drain();
    write(file(), "more");
    EXPECT_EQ(watcher.wait(10s), Wake::change);
    watcher.watch({});
    drain();
    write(file(), "ignored");
    EXPECT_EQ(watcher.wait(200ms), Wake::timeout);
}

TEST(ReportLayout, OnlyAmountsAndUnitsMayDiffer) {
    const auto before = reportOf(1);
    EXPECT_TRUE(sameLayout(before, reportOf(2)));
    EXPECT_NE(before.sections, reportOf(2).sections);
    auto other = before;
    other.sections[0].rows[0].metric = "Input";
    EXPECT_FALSE(sameLayout(before, other));
    other = before;
    other.sections[0].partial = true;
    EXPECT_FALSE(sameLayout(before, other));
    other = before;
    other.sections[0].rows[0] = {"No data", "Unavailable", ""};
    EXPECT_FALSE(sameLayout(before, other));
    other = before;
    other.sections.clear();
    EXPECT_FALSE(sameLayout(before, other));
}
} // namespace
} // namespace aum::test
