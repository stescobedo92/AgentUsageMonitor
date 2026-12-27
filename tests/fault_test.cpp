// Fails each memory allocation in turn. A separate program because it replaces operator new.
#include "collectors/collector.h"
#include "fixture.h"
#include "platform/error.h"
#include "platform/sqlite.h"
#include "processes.h"
#include "ui/live.h"
#include "ui/report.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <new>
#include <thread>
#include <utility>

#ifdef _WIN32
#include "ui/windows/list.h"
#include "ui/windows/tray.h"
#include <commctrl.h>
#endif

namespace {
// Counts down to one failure. Negative means never. Per thread, so only the tested code fails.
thread_local long remaining = -1;
thread_local bool exhausted = false; // Every allocation fails.
std::atomic<long> live = 0;

bool failNow() noexcept { return exhausted || (remaining >= 0 && remaining-- == 0); }

void* tryAllocate(std::size_t size) noexcept {
    void* memory = failNow() ? nullptr : std::malloc(size ? size : 1);
    if (memory) ++live;
    return memory;
}

void* allocate(std::size_t size) {
    if (void* memory = tryAllocate(size)) return memory;
    throw std::bad_alloc();
}

void release(void* memory) noexcept {
    if (memory) --live;
    std::free(memory);
}

sqlite3_mem_methods original;

// Runs before main, while SQLite is not yet initialized.
const bool sqliteReady = [] {
    if (sqlite3_config(SQLITE_CONFIG_GETMALLOC, &original) != SQLITE_OK) return false;
    auto failing = original;
    failing.xMalloc = [](int size) { return failNow() ? nullptr : original.xMalloc(size); };
    failing.xRealloc = [](void* memory, int size) { return failNow() ? nullptr : original.xRealloc(memory, size); };
    return sqlite3_config(SQLITE_CONFIG_MALLOC, &failing) == SQLITE_OK;
}();
} // namespace

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return tryAllocate(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return tryAllocate(size); }
void operator delete(void* memory) noexcept { release(memory); }
void operator delete[](void* memory) noexcept { release(memory); }
void operator delete(void* memory, std::size_t) noexcept { release(memory); }
void operator delete[](void* memory, std::size_t) noexcept { release(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { release(memory); }
void operator delete[](void* memory, const std::nothrow_t&) noexcept { release(memory); }

namespace aum::test {
namespace {

// Repeats the work with the first, second, third... allocation failing until none is left.
// Returns how many places failed. The work must release everything each time. `check` runs
// after each attempt, before a later one could repair the damage.
template<typename Work, typename Check = void (*)()>
long failEach(Work work, Check check = [] {}) {
    work(); // Creates process-wide caches, which are not leaks.
    for (long place = 0;; ++place) {
        const auto before = live.load();
        const auto database = sqlite3_memory_used();
        remaining = place;
        try {
            work();
        } catch (const std::bad_alloc&) {
            // Expected. Any other exception fails the test.
        }
        const bool reached = remaining < 0;
        remaining = -1;
        check();
        EXPECT_EQ(live.load(), before) << "allocation " << place;
        EXPECT_EQ(sqlite3_memory_used(), database) << "allocation " << place;
        if (!reached || ::testing::Test::HasFailure()) return place;
    }
}

int openHandles() {
#ifdef _WIN32
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return static_cast<int>(count);
#elif defined(__linux__)
    return static_cast<int>(std::distance(fs::directory_iterator("/proc/self/fd"), {}));
#else
    return 0;
#endif
}

class Faults : public TemporaryDirectory {
protected:
    void SetUp() override {
        TemporaryDirectory::SetUp();
        ASSERT_TRUE(sqliteReady);
        write(directory / "stats-cache.json",
              R"({"modelUsage":{"m":{"inputTokens":8,"outputTokens":2}},"lastComputedDate":"2026-01-15","totalSessions":3})");
        sqlite3* raw = nullptr;
        const auto created = sqlite3_open((directory / "state_5.sqlite").string().c_str(), &raw);
        const sqlite::Database db(raw);
        ASSERT_EQ(created, SQLITE_OK);
        ASSERT_EQ(sqlite3_exec(raw, "CREATE TABLE threads(tokens_used INTEGER); INSERT INTO threads VALUES(40),(2)",
                               nullptr, nullptr, nullptr), SQLITE_OK);
    }
};

TEST_F(Faults, ClaudeCacheIsCompleteOrFails) {
    const auto file = directory / "stats-cache.json";
    const auto expected = readClaude(file).metrics;
    ASSERT_EQ(expected.size(), 3u);
    const auto handles = openHandles();
    const auto places = failEach([&] { EXPECT_EQ(readClaude(file).metrics, expected); });
    EXPECT_GT(places, 10);
    EXPECT_EQ(openHandles(), handles);
}

TEST_F(Faults, DatabaseIsCompleteOrUnavailable) {
    const auto file = directory / "state_5.sqlite";
    const auto expected = readCodex(file).metrics;
    ASSERT_EQ(expected, (std::vector<Measurement>{{Metric::total, 42}}));
    const auto handles = openHandles();
    const auto places = failEach([&] {
        const auto usage = readCodex(file);
        if (usage.status == Status::ready) EXPECT_EQ(usage.metrics, expected);
        else EXPECT_TRUE(usage.metrics.empty());
    });
    EXPECT_GT(places, 50);
    EXPECT_EQ(openHandles(), handles);
}

TEST_F(Faults, ReportNeverShowsAPartialNumber) {
    const Locations locations{{}, directory, directory, {}};
    using Rows = std::vector<std::pair<std::string_view, std::string_view>>;
    const std::array<Rows, 2> expected{Rows{{"Thread total", "42"}},
                                       Rows{{"Input", "8"}, {"Output", "2"}, {"Sessions", "3"}}};
    const auto places = failEach([&] {
        const auto report = buildReport(locations);
        ASSERT_EQ(report.sections.size(), expected.size());
        for (auto i = 0uz; i < expected.size(); ++i) {
            const auto& rows = report.sections[i].rows;
            if (rows.size() == 1 && rows[0].amount == "Unavailable") continue;
            EXPECT_TRUE(std::ranges::equal(rows, expected[i], [](const Row& row, const auto& pair) {
                return row.metric == pair.first && row.amount == pair.second;
            })) << report.sections[i].name;
        }
    });
    EXPECT_GT(places, 100);
}

TEST(ProcessFaults, TheSearchRecoversAfterEveryFailure) {
    auto table = std::make_unique<FixedTable>();
    table->programs = {claude(10, 1, 100), claude(11, 10, 200), other(20, 11, 300), other(30, 1, 100, "codex")};
    AgentFinder finder(std::move(table), knownFolders());
    const auto expected = present(finder.find());
    ASSERT_EQ(expected.rows.size(), 2u);
    const auto places = failEach([&] {
        // Remembered results would change the number of allocations between attempts.
        auto fresh = std::make_unique<FixedTable>();
        fresh->programs = {claude(10, 1, 100), other(20, 10, 300), other(30, 1, 100, "codex")};
        AgentFinder search(std::move(fresh), knownFolders());
        const auto report = present(search.find());
        const auto launcher = search.launcherOf(20);
        const auto both = withAgents(Report{}, report);
        EXPECT_TRUE(launcher);
        EXPECT_EQ(both.sections.size(), 1u);
    });
    EXPECT_GT(places, 30);
    // One failure inside a search must not damage what the search remembers.
    for (long place = 0; place < places; ++place) {
        remaining = place;
        try {
            static_cast<void>(finder.find());
        } catch (const std::bad_alloc&) {
            // Expected
        }
        remaining = -1;
        ASSERT_EQ(present(finder.find()), expected) << "allocation " << place;
    }
}

TEST(ProcessFaults, RealProgramsLeaveNoOpenHandles) {
    auto finder = localAgentFinder(localInstallFolders());
    static_cast<void>(finder.find());
    const int before = openHandles();
    failEach([] { static_cast<void>(systemProcesses()->list(stoppedToken())); });
    for (int i = 0; i < 5; ++i) static_cast<void>(finder.find());
    EXPECT_LE(openHandles(), before);
}

TEST_F(Faults, CollectorRecoversAfterEveryFailure) {
    // Old files, so their results are remembered.
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    const auto handles = openHandles();
    const auto places = failEach([&] {
        Collector collector({{}, directory, directory, {}});
        const auto failing = std::exchange(remaining, -1);
        const auto first = collector.read(false);
        remaining = failing;
        std::vector<Reading> second;
        try {
            // Uses what the first read remembered, then replaces it.
            second = collector.read(false);
            second = collector.read(true);
        } catch (const std::bad_alloc&) {
            second.clear();
        }
        const auto left = std::exchange(remaining, -1);
        for (const auto& [agent, usage, reused] : second) {
            if (usage.status == Status::ready) EXPECT_FALSE(usage.metrics.empty());
            else EXPECT_TRUE(usage.metrics.empty());
        }
        second = collector.read(false);
        ASSERT_EQ(second.size(), first.size());
        for (auto i = 0uz; i < first.size(); ++i) EXPECT_EQ(second[i].usage.metrics, first[i].usage.metrics);
        remaining = left;
    });
    EXPECT_GT(places, 100);
    EXPECT_EQ(openHandles(), handles);
}

TEST(FaultyBoundary, SurvivesWithoutMemory) {
    int recovered = 0;
    exhausted = true;
    contain("test", [] { throw Error("expected by the test"); }, [&] { ++recovered; });
    contain("test", [] { static_cast<void>(std::string(100, 'x')); }, [&] { ++recovered; throw Error("again"); });
    exhausted = false;
    EXPECT_EQ(recovered, 2);
    recovered = 0;
    for (long place = 0; place < 20; ++place) {
        remaining = place;
        contain("test", [] { throw Error("expected by the test"); }, [&] { ++recovered; });
        remaining = -1;
    }
    EXPECT_EQ(recovered, 20);
}

#ifdef _WIN32
TEST(FaultyList, StaysUsableAfterEveryFailure) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
    ASSERT_TRUE(InitCommonControlsEx(&controls));
    const auto list = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | LVS_REPORT, 0, 0, 640, 480, nullptr, nullptr,
                                      GetModuleHandleW(nullptr), nullptr);
    ASSERT_NE(list, nullptr);
    const ScopeExit destroy([list] { DestroyWindow(list); });
    setupList(list);
    const Report report{"", {{"Codex", "state_5.sqlite · per thread", {{"Thread total", "42", "tokens"}}},
                             {"Claude Code", "stats-cache.json · per model", {{"Input", "8", "tokens"}}}}, ""};
    // The control does not tell whether it draws, so remember the last request it received.
    bool drawing = false;
    const auto record = [](HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR user) -> LRESULT {
        if (message == WM_SETREDRAW) *reinterpret_cast<bool*>(user) = w != FALSE;
        return DefSubclassProc(window, message, w, l);
    };
    ASSERT_TRUE(SetWindowSubclass(list, record, 1, reinterpret_cast<DWORD_PTR>(&drawing)));
    const auto places = failEach([&] { EXPECT_TRUE(displayList(list, report, true)); },
                                 [&] { EXPECT_TRUE(drawing); });
    EXPECT_GT(places, 1);
    ASSERT_TRUE(displayList(list, report, false));
    EXPECT_EQ(ListView_GetItemCount(list), 2);
}

TEST(WindowsObjects, TrayReleasesItsIconAndBitmaps) {
    const auto window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                        GetModuleHandleW(nullptr), nullptr);
    ASSERT_NE(window, nullptr);
    const ScopeExit destroy([window] { DestroyWindow(window); });
    const auto objects = [] {
        const auto process = GetCurrentProcess();
        return std::pair(GetGuiResources(process, GR_GDIOBJECTS), GetGuiResources(process, GR_USEROBJECTS));
    };
    const auto use = [window] {
        Tray tray;
        tray.attach(window);
        tray.attach(window);
    };
    use(); // Loads the objects that the shell keeps.
    const auto before = objects();
    for (int i = 0; i < 5; ++i) use();
    EXPECT_EQ(objects(), before);
}
#endif

} // namespace
} // namespace aum::test
