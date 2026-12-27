// Latency of the local readers with generated files. Never touches a real profile.
#include "collectors/readers.h"
#include "process/agents.h"
#include "ui/report.h"

#include <benchmark/benchmark.h>
#include <sqlite3.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>
#include <thread>

namespace {
namespace fs = std::filesystem;

class Scratch {
public:
    Scratch() {
        std::random_device random;
        directory_ = fs::canonical(fs::temp_directory_path()) / ("aum-bench-" + std::to_string(random()));
        if (!fs::create_directory(directory_)) throw std::runtime_error("Unable to create a scratch directory");
    }
    ~Scratch() {
        std::error_code ignored;
        fs::remove_all(directory_, ignored);
    }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
    const fs::path& path() const { return directory_; }

private:
    fs::path directory_;
};

void execute(sqlite3* db, const std::string& sql) {
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

// Real rows carry other columns, so the scan also has to skip unrelated data.
void createDatabase(const fs::path& file, const std::string& table, const std::string& columns,
                    const std::string& values, std::int64_t rows) {
    sqlite3* raw = nullptr;
    const int rc = sqlite3_open(reinterpret_cast<const char*>(file.u8string().c_str()), &raw);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (rc != SQLITE_OK) throw std::runtime_error("Unable to create a database");
    execute(raw, "PRAGMA journal_mode=OFF; PRAGMA synchronous=OFF");
    execute(raw, "CREATE TABLE " + table + "(id INTEGER PRIMARY KEY, filler BLOB, " + columns + ")");
    execute(raw, "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<" + std::to_string(rows) +
                 ") INSERT INTO " + table + " SELECT i, zeroblob(300), " + values + " FROM n");
}

void createCodex(const fs::path& directory, std::int64_t rows) {
    createDatabase(directory / "state_5.sqlite", "threads", "tokens_used INTEGER NOT NULL DEFAULT 0", "i", rows);
}

void createOpenCode(const fs::path& directory, std::int64_t rows) {
    createDatabase(directory / "opencode.db", "session_v2",
                   "tokens_input, tokens_output, tokens_reasoning, tokens_cache_read, tokens_cache_write",
                   "i, i, i, i, i", rows);
}

void createClaude(const fs::path& directory, std::int64_t models) {
    std::ofstream out(directory / "stats-cache.json", std::ios::binary);
    out << R"({"version":2,"lastComputedDate":"2026-01-15","modelUsage":{)";
    for (std::int64_t i = 0; i < models; ++i) {
        out << (i ? "," : "") << "\"sample-" << i << R"(":{"inputTokens":1000,"outputTokens":200,)"
            << R"("cacheReadInputTokens":3000,"cacheCreationInputTokens":400,"webSearchRequests":1})";
    }
    out << R"(},"totalSessions":10,"totalMessages":20})";
    if (!out.flush()) throw std::runtime_error("Unable to write a cache");
}

template <aum::Reader Read>
void readFile(benchmark::State& state, const fs::path& file) {
    for (auto _ : state) {
        auto usage = Read(file, {});
        if (usage.status != aum::Status::ready) {
            state.SkipWithError("The reader rejected the generated file");
            break;
        }
        benchmark::DoNotOptimize(usage);
    }
    state.SetComplexityN(state.range(0));
}

void codexRows(benchmark::State& state) {
    const Scratch scratch;
    createCodex(scratch.path(), state.range(0));
    readFile<aum::readCodex>(state, scratch.path() / "state_5.sqlite");
}
BENCHMARK(codexRows)->RangeMultiplier(10)->Range(1000, 1000000)->Unit(benchmark::kMillisecond)->Complexity(benchmark::oN);

void openCodeRows(benchmark::State& state) {
    const Scratch scratch;
    createOpenCode(scratch.path(), state.range(0));
    readFile<aum::readOpenCode>(state, scratch.path() / "opencode.db");
}
BENCHMARK(openCodeRows)->RangeMultiplier(10)->Range(1000, 100000)->Unit(benchmark::kMillisecond)->Complexity(benchmark::oN);

void claudeModels(benchmark::State& state) {
    const Scratch scratch;
    createClaude(scratch.path(), state.range(0));
    readFile<aum::readClaude>(state, scratch.path() / "stats-cache.json");
}
// The parser accepts at most 100,000 events, about 7,600 models.
BENCHMARK(claudeModels)->Arg(4)->Arg(100)->Arg(1000)->Arg(7000)->Unit(benchmark::kMillisecond)->Complexity(benchmark::oNLogN);

// No command exists, so every agent checks every directory.
void detectionDirectories(benchmark::State& state) {
    const Scratch scratch;
    aum::Locations locations;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        locations.searchPath.push_back(scratch.path() / std::to_string(i));
        fs::create_directory(locations.searchPath.back());
    }
    for (auto _ : state) benchmark::DoNotOptimize(aum::detectAgents(locations));
    state.SetComplexityN(state.range(0));
}
BENCHMARK(detectionDirectories)->Arg(10)->Arg(50)->Arg(200)->Unit(benchmark::kMillisecond)->Complexity(benchmark::oN);

// The same search again while no folder changed.
void detectionUnchanged(benchmark::State& state) {
    const Scratch scratch;
    aum::Locations locations;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        locations.searchPath.push_back(scratch.path() / std::to_string(i));
        fs::create_directory(locations.searchPath.back());
    }
    // Recent folders are always searched again.
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    aum::CommandSearch search;
    benchmark::DoNotOptimize(aum::detectAgents(locations, search));
    for (auto _ : state) benchmark::DoNotOptimize(aum::detectAgents(locations, search));
    state.SetComplexityN(state.range(0));
}
BENCHMARK(detectionUnchanged)->Arg(10)->Arg(50)->Arg(200)->Unit(benchmark::kMillisecond)->Complexity(benchmark::oN);

// What the automatic check costs while nothing changes. It must not depend on the rows.
void unchangedSources(benchmark::State& state) {
    const Scratch scratch;
    createCodex(scratch.path(), state.range(0));
    createOpenCode(scratch.path(), state.range(0));
    createClaude(scratch.path(), 4);
    aum::Locations locations{{}, scratch.path(), scratch.path(), scratch.path()};
    for (int i = 0; i < 40; ++i) {
        locations.searchPath.push_back(scratch.path() / std::to_string(i));
        fs::create_directory(locations.searchPath.back());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    aum::Collector collector(locations);
    benchmark::DoNotOptimize(collector.read(false));
    for (auto _ : state) {
        const auto readings = collector.read(false);
        if (readings.size() != 3 || !std::ranges::all_of(readings, &aum::Reading::reused)) {
            state.SkipWithError("An unchanged source was read again");
            break;
        }
    }
}
BENCHMARK(unchangedSources)->Arg(100)->Arg(100000)->Unit(benchmark::kMillisecond);

// A complete refresh. The argument scales all three sources together.
void fullReport(benchmark::State& state) {
    const Scratch scratch;
    createCodex(scratch.path(), state.range(0));
    createOpenCode(scratch.path(), state.range(0));
    createClaude(scratch.path(), 4);
    aum::Locations locations{{}, scratch.path(), scratch.path(), scratch.path()};
    for (int i = 0; i < 40; ++i) locations.searchPath.push_back(scratch.path() / std::to_string(i));
    for (auto _ : state) {
        auto report = aum::buildReport(locations);
        if (report.sections.size() != 3) {
            state.SkipWithError("The report is incomplete");
            break;
        }
        benchmark::DoNotOptimize(report);
    }
}
BENCHMARK(fullReport)->Arg(100)->Arg(10000)->Arg(100000)->Unit(benchmark::kMillisecond);
// The programs of this computer. Only the time is reported.
void runningPrograms(benchmark::State& state) {
    const auto table = aum::systemProcesses();
    std::size_t count = 0;
    for (auto _ : state) {
        const auto list = table->list({});
        count = list.entries.size();
    }
    state.counters["programs"] = static_cast<double>(count);
}
BENCHMARK(runningPrograms)->Unit(benchmark::kMillisecond);

// The same with the search for agents, as repeated while a window is open.
void runningAgents(benchmark::State& state) {
    auto finder = aum::localAgentFinder(aum::localInstallFolders());
    for (auto _ : state) benchmark::DoNotOptimize(finder.find());
}
BENCHMARK(runningAgents)->Unit(benchmark::kMillisecond);

// A fixed list with one agent among a hundred programs. Shows the growth without the system.
class GeneratedTable final : public aum::ProcessTable {
public:
    explicit GeneratedTable(std::int64_t count) {
        list_.taken = 1'000'000;
        for (std::int64_t i = 1; i <= count; ++i) {
            const auto id = static_cast<std::uint32_t>(i);
            list_.entries.push_back({id, id / 2, id, i % 100 == 0 ? "claude" : "program"});
        }
    }
    aum::ProcessList list(const aum::StopToken&) override { return list_; }
    aum::ProcessDetails details(const aum::ProcessEntry& entry, const aum::ProcessList&, aum::Detail) override {
        return {aum::Access::granted, entry.created, {}};
    }

private:
    aum::ProcessList list_;
};

void agentSearch(benchmark::State& state) {
    aum::AgentFinder finder(std::make_unique<GeneratedTable>(state.range(0)), {});
    for (auto _ : state) benchmark::DoNotOptimize(finder.find());
    state.SetComplexityN(state.range(0));
}
BENCHMARK(agentSearch)->Arg(500)->Arg(5000)->Arg(50000)->Unit(benchmark::kMillisecond)->Complexity(benchmark::oN);
} // namespace
