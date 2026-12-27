#include "collectors/collector.h"
#include "fixture.h"

#include <sqlite3.h>

#include <atomic>
#include <chrono>
#include <set>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace aum::test {
namespace {
using namespace std::chrono_literals;

class Collecting : public TemporaryDirectory {
protected:
    using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;

    static Database open(const fs::path& file) {
        sqlite3* raw = nullptr;
        const auto path = file.u8string();
        EXPECT_EQ(sqlite3_open(reinterpret_cast<const char*>(path.c_str()), &raw), SQLITE_OK);
        return {raw, sqlite3_close};
    }
    static void execute(const Database& db, const std::string& sql) {
        ASSERT_EQ(sqlite3_exec(db.get(), sql.c_str(), nullptr, nullptr, nullptr), SQLITE_OK) << sqlite3_errmsg(db.get());
    }
    std::set<fs::path> names() const {
        std::set<fs::path> result;
        for (const auto& entry : fs::directory_iterator(directory)) result.insert(entry.path().filename());
        return result;
    }
    // Recent files are always read again, so wait until their times are reliable.
    static void settle() { std::this_thread::sleep_for(2100ms); }
    static std::uint64_t total(const std::vector<Reading>& readings) {
        return readings.size() == 1 && !readings[0].usage.metrics.empty() ? readings[0].usage.metrics[0].amount : 0;
    }
};

TEST_F(Collecting, ParsesTheCacheOnlyAfterAChange) {
    const auto file = directory / "stats-cache.json";
    const auto cache = [](char digit) {
        return std::string(R"({"modelUsage":{"m":{"inputTokens":)") + digit + R"(,"outputTokens":1}}})";
    };
    write(file, cache('4'));
    Collector collector({{}, {}, directory, {}});
    EXPECT_EQ(total(collector.read(false)), 4u);
    auto readings = collector.read(false);
    EXPECT_FALSE(readings.at(0).reused) << "A recent change is not reliable";
    settle();
    EXPECT_FALSE(collector.read(false).at(0).reused);
    readings = collector.read(false);
    EXPECT_TRUE(readings.at(0).reused);
    EXPECT_EQ(total(readings), 4u);
    EXPECT_FALSE(collector.read(true).at(0).reused) << "The user asked to read everything";
    EXPECT_TRUE(collector.read(false).at(0).reused);

    // The same size and the same time of writing do not hide a change.
    const auto time = fs::last_write_time(file);
    write(file, cache('5'));
    fs::last_write_time(file, time);
    EXPECT_EQ(total(collector.read(false)), 5u);

    // The path is still checked when the content is known.
    settle();
    static_cast<void>(collector.read(false));
    fs::create_hard_link(file, directory / "second");
    EXPECT_TRUE(collector.read(false).empty());
}

TEST_F(Collecting, NoticesEveryCommitOfAnOpenDatabase) {
#ifndef _WIN32
    if (geteuid() == 0) GTEST_SKIP() << "SQLite changes the owner of the log for the administrator";
#endif
    const auto file = directory / "state_5.sqlite";
    const auto db = open(file);
    execute(db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=OFF; CREATE TABLE threads(tokens_used INTEGER);"
                "INSERT INTO threads VALUES(1),(1),(1),(1),(1),(1);");
    // The next commit starts the log again, so its size stays the same.
    execute(db, "PRAGMA wal_checkpoint(RESTART); INSERT INTO threads VALUES(1);");
    settle();
    Collector collector({{}, directory, {}, {}});
    EXPECT_EQ(total(collector.read(false)), 7u);
    EXPECT_TRUE(collector.read(false).at(0).reused);
    const auto size = fs::file_size(fs::path(file) += "-wal");
    execute(db, "INSERT INTO threads VALUES(1);");
    EXPECT_EQ(fs::file_size(fs::path(file) += "-wal"), size) << "The test needs a log that does not grow";
    const auto readings = collector.read(false);
    EXPECT_FALSE(readings.at(0).reused);
    EXPECT_EQ(total(readings), 8u);
}

TEST_F(Collecting, CountersInsideTheFilesShowEveryCommit) {
    const auto file = directory / "state_5.sqlite";
    const auto db = open(file);
    const auto counters = [&] { return databaseState(file).value_or(SourceState{}).counters; };
    for (const char* mode : {"DELETE", "WAL"}) {
        execute(db, std::string("PRAGMA journal_mode=") + mode + "; CREATE TABLE IF NOT EXISTS threads(tokens_used INTEGER);"
                    "INSERT INTO threads VALUES(1);");
        const auto before = counters();
        EXPECT_EQ(counters(), before);
        execute(db, "UPDATE threads SET tokens_used=tokens_used+1;");
        // This does not depend on the precision of file times.
        EXPECT_NE(counters(), before) << mode;
    }
    EXPECT_EQ(databaseState(directory / "missing"), SourceState{});
}

TEST_F(Collecting, KnownContentBehindANewLinkIsNotUsed) {
    const auto profile = directory / "profile";
    fs::create_directories(profile);
    write(profile / "stats-cache.json", R"({"modelUsage":{"m":{"inputTokens":4,"outputTokens":1}}})");
    write(directory / "claude", "x");
    write(directory / "claude.cmd", "x");
    fs::permissions(directory / "claude", fs::perms::owner_all);
    settle();
    Collector collector({{directory}, {}, profile, {}});
    EXPECT_EQ(total(collector.read(false)), 4u);
    EXPECT_TRUE(collector.read(false).at(0).reused);
    // The file keeps its identity and its times.
    fs::rename(profile, directory / "moved");
    std::error_code error;
    fs::create_directory_symlink(directory / "moved", profile, error);
    if (error) GTEST_SKIP() << "Links are not permitted";
    const auto readings = collector.read(false);
    ASSERT_EQ(readings.size(), 1u);
    EXPECT_FALSE(readings[0].reused);
    EXPECT_EQ(readings[0].usage.status, Status::inaccessible);
}

TEST_F(Collecting, NoticesCommitsWithoutALog) {
    const auto db = open(directory / "state_5.sqlite");
    execute(db, "CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(1);");
    settle();
    Collector collector({{}, directory, {}, {}});
    EXPECT_EQ(total(collector.read(false)), 1u);
    EXPECT_TRUE(collector.read(false).at(0).reused);
    execute(db, "UPDATE threads SET tokens_used=9;");
    EXPECT_EQ(total(collector.read(false)), 9u);
}

TEST_F(Collecting, ALockedDatabaseIsTriedAgain) {
    const auto db = open(directory / "state_5.sqlite");
    execute(db, "CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(3);");
    settle();
    Collector collector({{}, directory, {}, {}});
    execute(db, "BEGIN EXCLUSIVE");
    EXPECT_EQ(collector.read(false).at(0).usage.status, Status::inaccessible);
    execute(db, "COMMIT");
    EXPECT_EQ(total(collector.read(false)), 3u);
}

TEST_F(Collecting, ReadingLeavesNoFilesBehind) {
#ifdef _WIN32
    const auto file = directory / fs::path(u8"a#b%41 \u03a9&c=1.sqlite");
#else
    const auto file = directory / fs::path(u8"a?immutable=0&b#c%41\\ \u03a9:d.sqlite");
#endif
    {
        const auto db = open(file);
        execute(db, "PRAGMA journal_mode=WAL; CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(6);");
    }
    ASSERT_EQ(names().size(), 1u);
    // The first read waits until the time of the last change can be trusted.
    EXPECT_FALSE(settled(*fileState(file)));
    EXPECT_EQ(readCodex(file).metrics, (std::vector<Measurement>{{Metric::total, 6}}));
    EXPECT_TRUE(settled(*fileState(file)));
    EXPECT_EQ(names().size(), 1u);
    // An unfinished log is still included.
    const auto writer = open(file);
    execute(writer, "INSERT INTO threads VALUES(4);");
    EXPECT_EQ(readCodex(file).metrics, (std::vector<Measurement>{{Metric::total, 10}}));
}

TEST_F(Collecting, AnUnfinishedTransactionIsNotIgnored) {
    const auto file = directory / "state_5.sqlite";
    execute(open(file), "PRAGMA journal_mode=WAL; CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(6);");
    // SQLite must undo a transaction with this file first, which a reader is not allowed to do.
    write(fs::path(file) += "-journal", std::string(4096, 'x'));
    settle();
    EXPECT_EQ(readCodex(file).status, Status::inaccessible);
}

TEST_F(Collecting, OnlyAKnownAndOldTimeIsTrusted) {
    const auto file = directory / "file";
    write(file, "x");
    auto state = *fileState(file);
    EXPECT_FALSE(settled(state));
    settle();
    EXPECT_TRUE(settled(state));
    EXPECT_TRUE(settled({})) << "A missing file";
    auto other = state;
    other.changed = 0;
    EXPECT_FALSE(settled(other)) << "This file system does not record changes";
    other = state;
    other.changed *= 2;
    EXPECT_FALSE(settled(other)) << "The clock was set back";
}

TEST_F(Collecting, AChangeDuringAReadWithoutLocksIsDiscarded) {
    const auto file = directory / "state_5.sqlite";
    // Large enough that the change arrives in the middle of a read.
    execute(open(file), "PRAGMA synchronous=OFF; PRAGMA journal_mode=WAL;"
                        "CREATE TABLE threads(id INTEGER PRIMARY KEY, tokens_used INTEGER, pad BLOB);"
                        "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<100000)"
                        "INSERT INTO threads SELECT i, 100, zeroblob(300) FROM n;");
    std::atomic<int> commits = 0;
    {
        const Worker writer([&](const StopToken&) {
            for (int i = 0; i < 2; ++i) {
                settle();
                std::this_thread::sleep_for(150ms);
                const auto db = open(file);
                sqlite3_busy_timeout(db.get(), 1000);
                commits += sqlite3_exec(db.get(), "PRAGMA synchronous=OFF; BEGIN IMMEDIATE;"
                    "UPDATE threads SET tokens_used=tokens_used-50 WHERE id<50;"
                    "UPDATE threads SET tokens_used=tokens_used+50 WHERE id>99951; COMMIT;",
                    nullptr, nullptr, nullptr) == SQLITE_OK;
            }
        });
        while (commits < 2) {
            const auto usage = readCodex(file);
            if (usage.status == Status::ready) {
                ASSERT_EQ(usage.metrics, (std::vector<Measurement>{{Metric::total, 10'000'000}}));
            }
        }
    }
}

TEST_F(Collecting, AWriterNeverCausesAWrongTotal) {
    const auto file = directory / "state_5.sqlite";
    execute(open(file), "PRAGMA journal_mode=WAL; CREATE TABLE threads(id INTEGER PRIMARY KEY, tokens_used INTEGER, pad BLOB);"
                        "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<400)"
                        "INSERT INTO threads SELECT i, 100, zeroblob(500) FROM n;");
    std::atomic<int> commits = 0;
    int complete = 0;
    {
        const Worker writer([&](const StopToken& stop) {
            for (int i = 0; !stop.stop_requested(); ++i) {
                // Closing the last connection empties the log, which allows reads without locks.
                sqlite3* raw = nullptr;
                const auto path = file.u8string();
                if (sqlite3_open(reinterpret_cast<const char*>(path.c_str()), &raw) == SQLITE_OK) {
                    sqlite3_busy_timeout(raw, 1000);
                    const auto from = std::to_string(1 + i % 200);
                    const auto to = std::to_string(400 - i % 200);
                    const auto sql = "PRAGMA synchronous=OFF; BEGIN IMMEDIATE;"
                        "UPDATE threads SET tokens_used=tokens_used-1 WHERE id=" + from + " AND tokens_used>0;"
                        "UPDATE threads SET tokens_used=tokens_used+changes() WHERE id=" + to + "; COMMIT;";
                    commits += sqlite3_exec(raw, sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK;
                }
                sqlite3_close(raw);
                if (i % 3 == 0) std::this_thread::sleep_for(1ms);
            }
        });
        // At least two seconds, and longer when this computer is busy.
        const auto begin = std::chrono::steady_clock::now();
        const auto elapsed = [&] { return std::chrono::steady_clock::now() - begin; };
        while (elapsed() < 2s || ((commits <= 10 || complete <= 10) && elapsed() < 60s)) {
            const auto usage = readCodex(file);
            if (usage.status == Status::ready) {
                ASSERT_EQ(usage.metrics, (std::vector<Measurement>{{Metric::total, 40000}}));
                ++complete;
            } else {
                ASSERT_EQ(usage.status, Status::inaccessible);
            }
        }
    }
    EXPECT_GT(commits, 10);
    EXPECT_GT(complete, 10);
}

TEST_F(Collecting, NoticesNewRemovedAndChangedCommands) {
#ifdef _WIN32
    const auto command = directory / "gemini.cmd";
#else
    const auto command = directory / "gemini";
#endif
    const auto index = static_cast<std::size_t>(AgentId::gemini);
    CommandSearch search;
    const std::vector folders{directory, directory / "missing"};
    settle();
    EXPECT_FALSE(search.find(folders, {})[index]);
    EXPECT_FALSE(search.find(folders, {})[index]);
    write(command, "x");
    fs::permissions(command, fs::perms::owner_all);
    EXPECT_TRUE(search.find(folders, {})[index]);
    settle();
    EXPECT_TRUE(search.find(folders, {})[index]);
#ifndef _WIN32
    // Permissions change without changing the folder.
    fs::permissions(command, fs::perms::owner_read);
    EXPECT_FALSE(search.find(folders, {})[index]);
    fs::permissions(command, fs::perms::owner_all);
    EXPECT_TRUE(search.find(folders, {})[index]);
#endif
    fs::remove(command);
    EXPECT_FALSE(search.find(folders, {})[index]);
    fs::create_directory(directory / "missing");
    write(directory / "missing" / command.filename(), "x");
    fs::permissions(directory / "missing" / command.filename(), fs::perms::owner_all);
    EXPECT_TRUE(search.find(folders, {})[index]);
    EXPECT_FALSE(search.find(folders, stoppedToken())[index]);
}
} // namespace
} // namespace aum::test
