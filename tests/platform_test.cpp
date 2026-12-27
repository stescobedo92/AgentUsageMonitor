#include "fixture.h"
#include "platform/error.h"
#include "platform/resource.h"
#include "platform/sqlite.h"
#include "ui/report.h"

#include <chrono>
#include <future>

#ifdef _WIN32
#include <windows.h>
#endif

namespace aum::test {
namespace {
using namespace std::chrono_literals;

struct Counted {
    using type = int;
    static inline int closed = 0;
    static constexpr int empty() noexcept { return -1; }
    static void close(int) noexcept { ++closed; }
};
using Resource = Unique<Counted>;

TEST(Ownership, ClosesEachResourceExactlyOnce) {
    Counted::closed = 0;
    {
        Resource first(1);
        Resource second(std::move(first));
        EXPECT_FALSE(first);
        EXPECT_EQ(second.get(), 1);
        first = std::move(second);
        EXPECT_TRUE(first);
        EXPECT_EQ(Counted::closed, 0);
        first.reset(2);
        EXPECT_EQ(Counted::closed, 1);
        auto& same = first;
        first = std::move(same);
        EXPECT_EQ(first.get(), 2);
        EXPECT_EQ(Counted::closed, 1);
    }
    EXPECT_EQ(Counted::closed, 2);
    EXPECT_EQ(Resource(3).release(), 3);
    { const Resource empty; }
    EXPECT_EQ(Counted::closed, 2);
    static_assert(!std::is_copy_constructible_v<Resource> && std::is_nothrow_move_assignable_v<Resource>);
}

TEST(Ownership, ScopeExitRollsBackUnlessDismissed) {
    int undone = 0;
    try {
        const ScopeExit undo([&] { ++undone; });
        throw Error("Stop");
    } catch (const Error&) {
        EXPECT_EQ(undone, 1);
    }
    {
        ScopeExit undo([&] { ++undone; });
        undo.dismiss();
    }
    EXPECT_EQ(undone, 1);
}

template<typename T>
class Workers : public ::testing::Test {};
using WorkerTypes = ::testing::Types<Worker, fallback::Worker>;
TYPED_TEST_SUITE(Workers, WorkerTypes);

template<typename T>
void waitForStop(std::promise<void>& ready, std::atomic<int>& stopped, const T& token) {
    ready.set_value();
    while (!token.stop_requested()) std::this_thread::sleep_for(1ms);
    ++stopped;
}

TYPED_TEST(Workers, StopAndJoinOnDestructionAndReplacement) {
    std::atomic<int> stopped = 0;
    std::promise<void> first, second;
    {
        TypeParam worker([&](auto token) { waitForStop(first, stopped, token); });
        first.get_future().wait();
        worker = TypeParam([&](auto token) { waitForStop(second, stopped, token); });
        EXPECT_EQ(stopped, 1);
        second.get_future().wait();
        TypeParam moved(std::move(worker));
        EXPECT_EQ(stopped, 1);
    }
    EXPECT_EQ(stopped, 2);
}

TYPED_TEST(Workers, TokenOutlivesItsWorker) {
    std::function<bool()> requested;
    { TypeParam worker([&](auto token) { requested = [token] { return token.stop_requested(); }; }); }
    EXPECT_TRUE(requested());
    EXPECT_FALSE(TypeParam().request_stop());
}

TEST(Failures, DescriptionsKeepCausesAndDropPrivateText) {
    std::string text;
    try {
        try {
            throw fs::filesystem_error("cannot open", "secret-folder/prompt.txt",
                                       std::make_error_code(std::errc::permission_denied));
        } catch (const std::exception&) {
            std::throw_with_nested(Error("The settings were not saved"));
        }
    } catch (const std::exception& failure) {
        text = describe(failure);
    }
    EXPECT_TRUE(text.starts_with("The settings were not saved, caused by ")) << text;
    EXPECT_TRUE(text.contains("error ")) << text;
    EXPECT_FALSE(text.contains("secret")) << text;
    EXPECT_FALSE(text.contains("cannot open")) << text;
    EXPECT_EQ(describe(std::bad_alloc()), "out of memory");
    EXPECT_EQ(describe(std::logic_error("private")), "unexpected failure");
}

void nest(int depth) {
    if (depth == 0) throw Error("root");
    try {
        nest(depth - 1);
    } catch (...) {
        std::throw_with_nested(Error("level"));
    }
}

TEST(Failures, DescriptionsAreBounded) {
    try {
        nest(50);
    } catch (const std::exception& failure) {
        const auto text = describe(failure);
        EXPECT_LT(text.size(), 200u);
        EXPECT_FALSE(text.contains("root"));
    }
}

TEST(Failures, NothingCrossesABoundary) {
    int recovered = 0;
    contain("test", [] {}, [&] { ++recovered; });
    EXPECT_EQ(recovered, 0);
    contain("test", [] { throw Error("expected by the test"); }, [&] { ++recovered; });
    contain("test", [] { throw 42; }, [&] { ++recovered; throw 43; });
    EXPECT_EQ(recovered, 2);
}

TEST(Failures, SystemCodesMapToPortableConditions) {
    const std::error_condition busy(SQLITE_BUSY, sqlite::category());
    EXPECT_EQ(sqlite::error(SQLITE_BUSY_SNAPSHOT), busy);
    EXPECT_NE(sqlite::error(SQLITE_CORRUPT), busy);
    EXPECT_EQ(sqlite::error(SQLITE_BUSY).message(), "database is locked");
#ifdef _WIN32
    const std::error_code denied(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), hresultCategory());
    EXPECT_EQ(denied, std::errc::permission_denied);
    EXPECT_EQ(std::error_code(E_OUTOFMEMORY, hresultCategory()), std::errc::not_enough_memory);
    EXPECT_FALSE(denied.message().empty());
    // The standard category already describes plain Win32 codes.
    EXPECT_EQ(std::error_code(ERROR_FILE_NOT_FOUND, std::system_category()), std::errc::no_such_file_or_directory);
#endif
}

std::optional<Report> waitFor(Refresh& refresh) {
    for (int i = 0; i < 5000; ++i) {
        if (auto report = refresh.poll()) return report;
        std::this_thread::sleep_for(1ms);
    }
    return std::nullopt;
}

TEST(BackgroundRefresh, FailureBecomesASafeMessageAndCanBeRetried) {
    Refresh refresh(+[](const StopToken&) -> Report { throw std::runtime_error("private detail"); });
    for (int attempt = 0; attempt < 2; ++attempt) {
        ASSERT_TRUE(refresh.start());
        const auto report = waitFor(refresh);
        ASSERT_TRUE(report);
        EXPECT_EQ(report->summary, "Unable to finish reading local data. Try refreshing.");
        EXPECT_TRUE(report->sections.empty());
        EXPECT_FALSE(refresh.poll());
    }
}

TEST(BackgroundRefresh, OnlyOneRunsAndClosingStopsIt) {
    static std::atomic<int> stopped;
    stopped = 0;
    {
        Refresh refresh(+[](const StopToken& stop) {
            while (!stop.stop_requested()) std::this_thread::sleep_for(1ms);
            ++stopped;
            return Report{};
        });
        ASSERT_TRUE(refresh.start());
        EXPECT_FALSE(refresh.start());
        EXPECT_FALSE(refresh.poll());
        refresh.stop();
        EXPECT_EQ(stopped, 1);
        EXPECT_FALSE(refresh.poll());
        ASSERT_TRUE(refresh.start());
    }
    EXPECT_EQ(stopped, 2);
}

TEST(BackgroundRefresh, UncollectedReportDoesNotBlockTheNext) {
    static std::atomic<int> runs;
    runs = 0;
    Refresh refresh(+[](const StopToken&) { return Report{std::to_string(++runs), {}, {}}; });
    ASSERT_TRUE(refresh.start());
    bool restarted = false;
    for (int i = 0; i < 5000 && !(restarted = refresh.start()); ++i) std::this_thread::sleep_for(1ms);
    ASSERT_TRUE(restarted);
    const auto report = waitFor(refresh);
    ASSERT_TRUE(report);
    EXPECT_EQ(report->summary, "2");
}

} // namespace
} // namespace aum::test
