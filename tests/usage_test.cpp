#include "fixture.h"
#include "ui/report.h"

#include <limits>

namespace aum::test {
namespace {

class Claude : public TemporaryDirectory {
protected:
    Usage parse(std::string_view json) {
        auto file = directory / "stats-cache.json";
        write(file, json);
        return readUsage({AgentId::claude, true, {}, file, readClaude});
    }
};

TEST_F(Claude, AddsModelCountersOnceAndPreservesExplicitZero) {
    const auto result = parse(R"({
        "version":2, "lastComputedDate":"2024-02-29",
        "modelUsage": {
          "a":{"inputTokens":10,"outputTokens":0,"cacheReadInputTokens":40,
               "cacheCreationInputTokens":6,"webSearchRequests":1,"costUSD":1.5},
          "b":{"inputTokens":2,"outputTokens":0,"cacheReadInputTokens":8,
               "cacheCreationInputTokens":3,"webSearchRequests":2}
        },
        "dailyModelTokens":[{"total":1000}], "totalSessions":5, "totalMessages":11
    })");
    EXPECT_EQ(result.status, Status::ready);
    EXPECT_EQ(result.asOf, "2024-02-29");
    EXPECT_EQ(result.metrics, (std::vector<Measurement>{
        {Metric::input, 12}, {Metric::output, 0}, {Metric::cacheRead, 48}, {Metric::cacheWrite, 9},
        {Metric::searches, 3}, {Metric::sessions, 5}, {Metric::messages, 11}}));
}

TEST_F(Claude, MissingCountersAreNeitherZeroNorSubtotals) {
    const auto result = parse(R"({"modelUsage":{"a":{"inputTokens":12,"outputTokens":8},
                                "b":{"outputTokens":2}},"lastComputedDate":"2025-02-29"})");
    EXPECT_EQ(result.status, Status::partial);
    EXPECT_EQ(result.metrics, (std::vector<Measurement>{{Metric::output, 10}}));
    EXPECT_TRUE(result.asOf.empty());
}

TEST_F(Claude, EmptyCacheHasNoMetrics) {
    const auto result = parse(R"({"modelUsage":{}})");
    EXPECT_EQ(result.status, Status::empty);
    EXPECT_TRUE(result.metrics.empty());
}

TEST_F(Claude, RejectsMalformedInvalidAndAmbiguousInput) {
    for (const auto& text : {"invalid", "[]", "{}", R"({"modelUsage":[]})",
                             R"({"modelUsage":{"m":null}})",
                             R"({"modelUsage":{"m":{"inputTokens":-1}}})",
                             R"({"modelUsage":{"m":{"inputTokens":"42"}}})",
                             R"({"modelUsage":{"m":{"outputTokens":0.5}}})",
                             R"({"modelUsage":{"m":{"inputTokens":1,"inputTokens":2}}})",
                             R"({"modelUsage":{"m":{"inputTokens":1},"m":{"inputTokens":2}}})",
                             R"({"modelUsage":{"m":{"inputTokens":1}},"modelUsage":{}})",
                             R"({"modelUsage":{"m":{"inputTokens":1}},"x":{"a":1,"a":2}})",
                             R"({"modelUsage":{"m":[]}})", R"({"modelUsage":{"m":7}})",
                             R"({"modelUsage":{"m":{"inputTokens":{}}}})", R"({"modelUsage":{"m":{"inputTokens":[1]}}})",
                             R"({"modelUsage":{},"totalSessions":-1})", R"({"modelUsage":{},"totalMessages":"5"})",
                             R"([{"modelUsage":{"m":{"inputTokens":1}}}])", R"({"modelUsage":{"m":{"inputTokens":1}}} x)",
                             R"({"modelUsage":{"m":{"inputTokens":1}})",
                             R"({"modelUsage":{"m":{"inputTokens":18446744073709551616}}})",
                             R"({"modelUsage":{"a":{"inputTokens":18446744073709551615},"b":{"inputTokens":1}}})"}) {
        const auto result = parse(text);
        EXPECT_EQ(result.status, Status::incompatible) << text;
        EXPECT_TRUE(result.metrics.empty());
    }
}

TEST_F(Claude, CountsOnlyTheDocumentedPlaces) {
    const auto result = parse(R"({"totalSessions":4, "inputTokens":900,
        "daily":[{"modelUsage":{"x":{"inputTokens":900}},"totalSessions":900}],
        "modelUsage":{"m":{"nested":{"inputTokens":900,"totalSessions":900},"totalSessions":900,
                           "list":[{"inputTokens":900}],"inputTokens":3,"outputTokens":1}},
        "after":{"m":{"inputTokens":900}}})");
    EXPECT_EQ(result.status, Status::ready);
    EXPECT_EQ(result.metrics, (std::vector<Measurement>{
        {Metric::input, 3}, {Metric::output, 1}, {Metric::sessions, 4}}));
}

TEST_F(Claude, AcceptsTheDepthLimitButNotMore) {
    const auto nested = [](int levels, const std::string& innermost = {}) {
        return R"({"modelUsage":{},"totalSessions":1,"x":)" + std::string(levels, '[') + innermost +
               std::string(levels, ']') + "}";
    };
    EXPECT_EQ(parse(nested(32)).metrics.size(), 1u);
    EXPECT_EQ(parse(nested(31, "1")).metrics.size(), 1u);
    for (const auto* value : {"1", "{}", "[]", "null", "\"x\""}) {
        EXPECT_EQ(parse(nested(32, value)).status, Status::incompatible) << value;
    }
    EXPECT_EQ(parse(nested(33)).status, Status::incompatible);
}

TEST_F(Claude, StoppedReaderReturnsNothing) {
    parse(R"({"modelUsage":{"m":{"inputTokens":1,"outputTokens":1}}})");
    const auto usage = readClaude(directory / "stats-cache.json", stoppedToken());
    EXPECT_EQ(usage.status, Status::inaccessible);
    EXPECT_TRUE(usage.metrics.empty());
    EXPECT_TRUE(buildReport({{}, {}, directory, {}}, stoppedToken()).sections.empty());
}

TEST_F(Claude, BoundsInputSizeAndNesting) {
    EXPECT_EQ(parse(std::string(4 * 1024 * 1024 + 1, ' ')).status, Status::inaccessible);
    EXPECT_EQ(parse(std::string(60, '[') + std::string(60, ']')).status, Status::incompatible);
}

TEST_F(Claude, RejectsDenseInputAndEmbeddedTerminators) {
    std::string input = R"({"modelUsage":{"m":{"inputTokens":2}},"other":[0)";
    for (int i = 0; i < 100000; ++i) input += ",0";
    input += "]}";
    EXPECT_EQ(parse(input).status, Status::incompatible);
    std::string terminated = R"({"modelUsage":{"m":{"inputTokens":2}}})";
    terminated.append(1, '\0');
    terminated += "{}";
    EXPECT_EQ(parse(terminated).status, Status::incompatible);
}

TEST_F(Claude, RefreshReplacesInsteadOfAccumulatingSnapshots) {
    const auto first = parse(R"({"modelUsage":{"x":{"inputTokens":2}}})");
    const auto next = parse(R"({"modelUsage":{"x":{"inputTokens":3}}})");
    EXPECT_NE(first.metrics, next.metrics);
    EXPECT_EQ(next.metrics, (std::vector<Measurement>{{Metric::input, 3}}));
}

TEST(Display, UnitsAndNumberFormattingAreUnambiguous) {
    EXPECT_EQ(unit(Metric::input, 0), "tokens");
    EXPECT_EQ(unit(Metric::input, 1), "token");
    EXPECT_EQ(unit(Metric::searches, 4), "requests");
    EXPECT_EQ(unit(Metric::messages, 2), "messages");
    EXPECT_EQ(unit(Metric::sessions, 1), "session");
    EXPECT_EQ(formatNumber(0), "0");
    EXPECT_EQ(formatNumber(1234567), "1 234 567");
    EXPECT_EQ(formatNumber(std::numeric_limits<std::uint64_t>::max()), "18 446 744 073 709 551 615");
}

TEST_F(Claude, ReportContainsOnlySafePresentationData) {
    parse(R"({"modelUsage":{"internal-name":{"inputTokens":8,"outputTokens":0}},
              "lastComputedDate":"arbitrary text","unknown":"other fields"})");
    auto report = buildReport({{}, {}, directory, {}});
    ASSERT_EQ(report.sections.size(), 1u);
    const auto& section = report.sections.front();
    EXPECT_TRUE(report.summary.starts_with("Cumulative usage: 0 executables detected    ·    1 source with data"));
    EXPECT_EQ(section.source, "stats-cache.json · per model");
    EXPECT_EQ(section.note(), "Data only");
    EXPECT_NE(section.heading().find("Data only"), std::string::npos);
    EXPECT_EQ(section.heading().find("internal-name"), std::string::npos);
    EXPECT_EQ(section.heading().find("arbitrary"), std::string::npos);
    ASSERT_EQ(section.rows.size(), 2u);
    EXPECT_EQ(section.rows[0].metric, "Input");
    EXPECT_EQ(section.rows[1].metric, "Output");
    EXPECT_EQ(section.rows[0].amount, "8");
    EXPECT_EQ(section.rows[1].amount, "0");
    EXPECT_EQ(section.rows[1].unit, "tokens");
}

TEST(Display, EmptyReportExplainsWhyThereAreNoCards) {
    const auto report = buildReport({});
    EXPECT_TRUE(report.sections.empty());
    EXPECT_EQ(report.summary, "No agents or compatible data found on this device.");
    EXPECT_EQ(description(Status::unsupported), "No compatible local source");
    EXPECT_EQ(description(Status::empty), "No verifiable measurements");
}

TEST_F(Claude, UnsupportedReportHasNoFakeUnitOrValue) {
    parse("malformed");
    const auto report = buildReport({{}, {}, directory, {}});
    ASSERT_EQ(report.sections.size(), 1u);
    ASSERT_EQ(report.sections[0].rows.size(), 1u);
    EXPECT_EQ(report.sections[0].rows[0].amount, "Unavailable");
    EXPECT_TRUE(report.sections[0].rows[0].unit.empty());
}

} // namespace
} // namespace aum::test
