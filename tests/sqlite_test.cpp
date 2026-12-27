#include "fixture.h"

#include <sqlite3.h>

#include <chrono>
#include <future>
#include <memory>

namespace aum::test {
namespace {

class Counters : public TemporaryDirectory {
protected:
    fs::path file;
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{nullptr, sqlite3_close};

    void SetUp() override {
        TemporaryDirectory::SetUp();
        ASSERT_FALSE(directory.empty());
        file = directory / fs::path(u8"test Ω.sqlite");
        sqlite3* raw = nullptr;
        auto path = file.u8string();
        const auto rc = sqlite3_open(reinterpret_cast<const char*>(path.c_str()), &raw);
        db.reset(raw);
        ASSERT_EQ(rc, SQLITE_OK);
    }
    void TearDown() override {
        db.reset();
        TemporaryDirectory::TearDown();
    }
    void execute(const char* sql) {
        ASSERT_EQ(sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr), SQLITE_OK)
            << sqlite3_errmsg(db.get());
    }
};

TEST_F(Counters, IncludesArchivedThreadsWithoutReadingOtherFields) {
    execute("CREATE TABLE threads(tokens_used INTEGER, archived INTEGER, title TEXT, first_user_message TEXT);"
            "INSERT INTO threads VALUES(5,0,'a','a'),(12,1,'b','b');");
    const auto result = readCodex(file);
    EXPECT_EQ(result.status, Status::ready);
    EXPECT_EQ(result.metrics, (std::vector<Measurement>{{Metric::total, 17}}));
    EXPECT_EQ(readCodex(file).metrics, result.metrics);
}

TEST_F(Counters, StoppedReaderReturnsNothing) {
    execute("CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(5);");
    const auto stopped = readCodex(file, stoppedToken());
    EXPECT_EQ(stopped.status, Status::inaccessible);
    EXPECT_TRUE(stopped.metrics.empty());
}

TEST_F(Counters, StopInterruptsARunningQuery) {
    execute("CREATE TABLE threads(tokens_used INTEGER);"
            "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<300000)"
            "INSERT INTO threads SELECT 1 FROM n;");
    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    EXPECT_EQ(readCodex(file).metrics, (std::vector<Measurement>{{Metric::total, 300000}}));
    const auto complete = Clock::now() - begin;
    // A busy computer can delay the request until the query has finished, so try again.
    bool interrupted = false;
    for (int attempt = 0; attempt < 20 && !interrupted; ++attempt) {
        std::promise<void> started;
        Usage usage{Status::ready};
        {
            const Worker worker([&](const StopToken& stop) {
                started.set_value();
                usage = readCodex(file, stop);
            });
            started.get_future().wait();
            std::this_thread::sleep_for(complete / 10);
        }
        interrupted = usage.status == Status::inaccessible;
        EXPECT_EQ(usage.metrics.empty(), interrupted);
    }
    EXPECT_TRUE(interrupted);
}

TEST_F(Counters, ZeroDefaultsNullsAndEmptyTablesAreNotMeasurements) {
    execute("CREATE TABLE threads(tokens_used INTEGER DEFAULT 0);");
    EXPECT_EQ(readCodex(file).status, Status::empty);
    execute("INSERT INTO threads DEFAULT VALUES; INSERT INTO threads VALUES(NULL);");
    EXPECT_TRUE(readCodex(file).metrics.empty());
    execute("INSERT INTO threads VALUES(17);");
    const auto result = readCodex(file);
    EXPECT_EQ(result.status, Status::partial);
    EXPECT_EQ(result.metrics, (std::vector<Measurement>{{Metric::total, 17}}));
}

TEST_F(Counters, UncommittedMeasurementsAreIgnoredAndWalIsVisible) {
    execute("PRAGMA journal_mode=WAL; CREATE TABLE threads(tokens_used INTEGER);"
            "INSERT INTO threads VALUES(5); BEGIN; INSERT INTO threads VALUES(100);");
    EXPECT_EQ(readCodex(file).metrics, (std::vector<Measurement>{{Metric::total, 5}}));
    execute("COMMIT;");
    EXPECT_EQ(readCodex(file).metrics, (std::vector<Measurement>{{Metric::total, 105}}));
}

TEST_F(Counters, MissingCorruptAndLockedDatabasesDoNotBecomeZero) {
    const auto missing = directory / "missing.db";
    EXPECT_EQ(readCodex(missing).status, Status::missing);
    EXPECT_FALSE(fs::exists(missing));
    write(directory / "invalid.db", "not a database");
    EXPECT_EQ(readCodex(directory / "invalid.db").status, Status::incompatible);
    execute("CREATE TABLE threads(tokens_used INTEGER); BEGIN EXCLUSIVE;");
    EXPECT_EQ(readCodex(file).status, Status::inaccessible);
}

TEST_F(Counters, RejectsInvalidTypesNegativeValuesAndOverflow) {
    execute("CREATE TABLE threads(tokens_used);");
    for (const auto& value : {"1.5", "-1", "'5'", "x'42'", "9223372036854775807),(9223372036854775807),(4"}) {
        const auto sql = std::string("DELETE FROM threads; INSERT INTO threads VALUES(") + value + ");";
        execute(sql.c_str());
        const auto result = readCodex(file);
        EXPECT_EQ(result.status, Status::incompatible);
        EXPECT_TRUE(result.metrics.empty());
    }
}

TEST_F(Counters, DeclinesViewsAndComputedFields) {
    execute("CREATE TABLE other(content); INSERT INTO other VALUES(5);"
            "CREATE VIEW threads AS SELECT content AS tokens_used FROM other;");
    EXPECT_EQ(readCodex(file).status, Status::incompatible);
    execute("DROP VIEW threads; CREATE TABLE threads(content, tokens_used AS (length(content)));");
    EXPECT_EQ(readCodex(file).status, Status::incompatible);
}

TEST_F(Counters, RequiresRealSchemaEvenWithLookalikeMetadata) {
    execute("CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(12);"
            "CREATE TABLE pragma_table_list(name, type, schema);"
            "CREATE VIEW pragma_table_xinfo AS SELECT 1 AS hidden;");
    EXPECT_EQ(readCodex(file).metrics, (std::vector<Measurement>{{Metric::total, 12}}));
    execute("DROP TABLE threads; CREATE VIEW threads AS SELECT 99 AS tokens_used;");
    EXPECT_EQ(readCodex(file).status, Status::incompatible);
}

TEST_F(Counters, RejectsLinkedDatabaseAndSidecars) {
    execute("CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(8);");
    db.reset();
    const auto alias = directory / "copy";
    std::error_code error;
    fs::create_hard_link(file, alias, error);
    if (error) GTEST_SKIP() << "Hard links unavailable in this environment";
    EXPECT_EQ(readCodex(file).status, Status::inaccessible);
    fs::remove(alias);
    write(alias, "fixture");
    for (const auto* suffix : {"-wal", "-shm", "-journal"}) {
        auto sidecar = file;
        sidecar += suffix;
        fs::create_hard_link(alias, sidecar);
        EXPECT_EQ(readCodex(file).status, Status::inaccessible);
        fs::remove(sidecar);
    }
    EXPECT_EQ(readCodex(file).status, Status::ready);
}

TEST_F(Counters, UsesOnlyCompatibleSchema) {
    execute("CREATE TABLE threads(token_count INTEGER); CREATE TABLE session(data TEXT);");
    EXPECT_EQ(readCodex(file).status, Status::incompatible);
    EXPECT_EQ(readOpenCode(file).status, Status::incompatible);
}

TEST_F(Counters, OpenCodeMetricsStaySeparateAndMigrationsAreNotAddedTwice) {
    execute("CREATE TABLE session(tokens_input, tokens_output, tokens_reasoning, tokens_cache_read, tokens_cache_write);"
            "INSERT INTO session VALUES(7,4,0,5,1),(3,2,0,8,0);");
    const auto legacy = readOpenCode(file);
    EXPECT_EQ(legacy.metrics, (std::vector<Measurement>{
        {Metric::input, 10}, {Metric::output, 6}, {Metric::cacheRead, 13}, {Metric::cacheWrite, 1}}));
    execute("CREATE TABLE session_v2 AS SELECT * FROM session; INSERT INTO session_v2 VALUES(1,2,3,4,5);");
    const auto current = readOpenCode(file);
    EXPECT_EQ(current.status, Status::ready);
    EXPECT_EQ(current.metrics, (std::vector<Measurement>{
        {Metric::input, 11}, {Metric::output, 8}, {Metric::reasoning, 3},
        {Metric::cacheRead, 17}, {Metric::cacheWrite, 6}}));
}

} // namespace
} // namespace aum::test
