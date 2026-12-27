#include "fixture.h"
#include "platform/local_file.h"
#include "ui/report.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace aum::test {
namespace {

using Detection = TemporaryDirectory;

fs::path command(const fs::path& directory, const std::string& name) {
#ifdef _WIN32
    return directory / (name + ".cmd");
#else
    return directory / name;
#endif
}

TEST_F(Detection, EmptyLocationsAndStrayDirectoriesAreNotInstallations) {
    EXPECT_TRUE(detectAgents({}).empty());
    fs::create_directory(command(directory, "codex"));
    fs::create_directory(directory / ".claude");
    EXPECT_TRUE(detectAgents({{directory}, directory, directory, directory}).empty());
}

TEST_F(Detection, ExecutablesAreFoundOnceAndNeverInvoked) {
    const Locations locations{{directory, directory}, directory, directory, directory};
    for (const auto& name : {"codex", "claude", "opencode", "gemini", "copilot", "aider"}) {
        auto file = command(directory, name);
        write(file, "not an executable program");
        fs::permissions(file, fs::perms::owner_exec, fs::perm_options::add);
    }
    const auto agents = detectAgents(locations);
    ASSERT_EQ(agents.size(), 6u);
    for (const auto& agent : agents) {
        EXPECT_TRUE(agent.executableFound);
        const auto usage = readUsage(agent);
        EXPECT_EQ(usage.status, agent.reader ? Status::missing : Status::unsupported);
        EXPECT_TRUE(usage.metrics.empty());
    }
}

#ifndef _WIN32
TEST_F(Detection, NonExecutableRegularFileIsNotAnAgent) {
    write(command(directory, "aider"), "");
    EXPECT_TRUE(detectAgents({{directory}, {}, {}, {}}).empty());
}
#endif

TEST_F(Detection, CacheAloneDoesNotProveInstallation) {
    write(directory / "stats-cache.json", R"({"modelUsage":{"m":{"inputTokens":4}}})");
    auto agents = detectAgents({{}, {}, directory, {}});
    ASSERT_EQ(agents.size(), 1u);
    EXPECT_FALSE(agents.front().executableFound);
    EXPECT_EQ(agents.front().id, AgentId::claude);
    EXPECT_EQ(readUsage(agents.front()).metrics, (std::vector<Measurement>{{Metric::input, 4}}));
}

TEST_F(Detection, IgnoresOtherFilesAndUnknownStateVersions) {
    for (const auto& name : {"auth.json", "history.jsonl", "state_3.sqlite", "state_9.sqlite",
                             "settings.json", "config.toml", "opencode.db.backup"}) {
        write(directory / name, "{}");
    }
    EXPECT_TRUE(detectAgents({{}, directory, directory, directory}).empty());
}

TEST_F(Detection, RejectsDirectoriesAndLinksAsSources) {
    const auto cache = directory / "stats-cache.json";
    const Agent agent{AgentId::claude, true, {}, cache, readClaude};
    fs::create_directory(cache);
    EXPECT_EQ(readUsage(agent).status, Status::inaccessible);
    fs::remove(cache);
    write(directory / "other", "{}");
    std::error_code ec;
    fs::create_hard_link(directory / "other", cache, ec);
    if (!ec) {
        EXPECT_EQ(readUsage(agent).status, Status::inaccessible);
        EXPECT_FALSE(readCacheFile(cache));
        fs::remove(cache);
    }
    fs::create_symlink(directory / "other", cache, ec);
    if (!ec) {
        EXPECT_EQ(readUsage(agent).status, Status::inaccessible);
        EXPECT_FALSE(readCacheFile(cache));
    }
}

TEST_F(Detection, RejectsRelativeAmbiguousAndRedirectedSources) {
    EXPECT_EQ(sourceStatus("stats-cache.json"), Status::inaccessible);
    EXPECT_EQ(sourceStatus(directory / ".." / "stats-cache.json"), Status::inaccessible);
    std::string embedded = "file";
    embedded.push_back('\0');
    embedded += "extra";
    EXPECT_FALSE(usablePath(directory / embedded));
#ifdef _WIN32
    EXPECT_FALSE(usablePath(directory / "file:other"));
    EXPECT_FALSE(usablePath(LR"(\\server\share\file)"));
    // Names that cannot exist are missing, not unsafe.
    EXPECT_EQ(sourceStatus(directory / "a|b"), Status::missing);
    EXPECT_EQ(sourceStatus(directory / "a?" / "file"), Status::missing);
#else
    const auto pipe = directory / "pipe";
    ASSERT_EQ(::mkfifo(pipe.c_str(), 0600), 0);
    EXPECT_FALSE(readCacheFile(pipe));
#endif
}

#ifdef _WIN32
TEST_F(Detection, InvalidUnicodeInOnePathDoesNotHideOtherAgents) {
    const auto odd = directory / std::wstring(1, wchar_t{0xD800});
    fs::create_directory(odd);
    write(odd / "state_5.sqlite", "not a database");
    write(directory / "stats-cache.json", R"({"modelUsage":{"m":{"inputTokens":1,"outputTokens":1}}})");
    EXPECT_EQ(readCodex(odd / "state_5.sqlite").status, Status::inaccessible);
    const auto report = buildReport({{}, odd, directory, {}});
    ASSERT_EQ(report.sections.size(), 2u);
    EXPECT_EQ(report.sections[1].rows.size(), 2u);
}
#endif

TEST_F(Detection, DoesNotReadThroughLinkedSourceDirectories) {
    const auto data = directory / "data";
    const auto link = directory / "redirect";
    fs::create_directory(data);
    write(data / "stats-cache.json", R"({"modelUsage":{"m":{"inputTokens":1}}})");
    std::error_code error;
    fs::create_directory_symlink(data, link, error);
    if (error) GTEST_SKIP() << "Directory symlinks unavailable in this environment";
    EXPECT_EQ(readClaude(link / "stats-cache.json").status, Status::inaccessible);
    EXPECT_TRUE(detectAgents({{}, {}, link, {}}).empty());
}

} // namespace
} // namespace aum::test
