#include "fixture.h"
#include "processes.h"
#include "platform/environment.h"
#include "platform/resource.h"
#include "ui/live.h"

#include <algorithm>
#include <functional>
#include <map>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif
#ifdef __linux__
#include <sched.h>
#include <sys/mount.h>
#endif

namespace aum::test {
namespace {
using std::chrono::seconds;

struct Setup {
    FixedTable* table; // Owned by the finder
    AgentFinder finder;
};
Setup setup(std::vector<Program> programs, InstallFolders folders = knownFolders()) {
    auto table = std::make_unique<FixedTable>();
    auto* view = table.get();
    view->programs = std::move(programs);
    return {view, AgentFinder(std::move(table), std::move(folders))};
}

TEST(ProcessStat, ReadsTheFieldsAfterAnyName) {
    const auto line = [](std::string_view name) {
        return "4711 (" + std::string(name) + ") S 12 4711 4711 0 -1 4194560 1 0 0 0 1 2 0 0 20 0 8 0 98765 1 2 3\n";
    };
    for (const auto* name : {"claude", "", "a) S 1 2 (b", "two words", ") R 9", "line\nbreak"}) {
        const auto entry = parseProcessStat(line(name));
        ASSERT_TRUE(entry) << name;
        EXPECT_EQ(*entry, (ProcessEntry{4711, 12, 98765, name}));
    }
}

TEST(ProcessStat, RejectsAnythingElse) {
    const std::string fields = " 12 4711 4711 0 -1 4194560 1 0 0 0 1 2 0 0 20 0 8 0 98765 1";
    ASSERT_TRUE(parseProcessStat("1 (a) R" + fields));
    for (const auto& text : std::vector<std::string>{
             "", "1", "1 (a", "1 a) R" + fields, "x (a) R" + fields, " (a) R" + fields, "-1 (a) R" + fields,
             "4294967296 (a) R" + fields, "1 (a) ", "1 (a) R", "1 (a) R 12", "1 (a) R x" + fields.substr(3),
             "1 (a) R -1" + fields.substr(3), "1 (a) RR" + fields, "1 (a) Z" + fields, "1 (a) X" + fields,
             "1 (a) x" + fields, "1 (a) R" + fields.substr(0, fields.find("98765")),
             "1 (a) R" + fields.substr(0, fields.find("98765")) + "98765x 1",
             "1 (a) R" + fields.substr(0, fields.find("98765")) + "18446744073709551616 1"}) {
        EXPECT_FALSE(parseProcessStat(text)) << text;
    }
    // Every shortened line is rejected or gives the same result.
    const auto whole = "1 (a) R" + fields;
    for (auto length = 0uz; length < whole.size(); ++length) {
        if (const auto entry = parseProcessStat(whole.substr(0, length))) {
            EXPECT_EQ(entry->id, 1u);
            EXPECT_EQ(entry->parent, 12u);
        }
    }
}

TEST(AgentNames, OnlyExactNamesMatch) {
    EXPECT_EQ(agentNamed("claude"), AgentId::claude);
    EXPECT_EQ(agentNamed("claude.exe"), AgentId::claude);
    EXPECT_EQ(agentNamed("opencode.exe"), AgentId::openCode);
    EXPECT_EQ(agentNamed("codex-x86_64-pc-windows-msvc.exe"), AgentId::codex);
    EXPECT_EQ(agentNamed("codex-aarch64-pc-windows-msvc.exe"), AgentId::codex);
    EXPECT_EQ(agentNamed("aider"), AgentId::aider);
    for (const std::string name : {"", ".exe", "claud", "claude2", "claude ", " claude", "claude.exe.exe", "claude-desktop",
                                   "node", "python3", "opencode-desktop.exe", "cl\u0430ude"}) {
        EXPECT_FALSE(agentNamed(name)) << name;
    }
    EXPECT_FALSE(agentNamed(std::string(100'000, 'a')));
#ifdef _WIN32
    EXPECT_EQ(agentNamed("Claude.EXE"), AgentId::claude);
    EXPECT_EQ(agentNamed("claude.exe.old.1764"), AgentId::claude);
#elif defined(__linux__)
    EXPECT_FALSE(agentNamed("Claude"));
    EXPECT_TRUE(isGenericName("MainThread"));
#endif
#ifndef _WIN32
    EXPECT_TRUE(isGenericName("2.1.0"));
    EXPECT_FALSE(isGenericName("2.1.0-beta"));
    EXPECT_FALSE(isGenericName("21"));
#endif
    EXPECT_FALSE(isGenericName("claude"));
    EXPECT_FALSE(isGenericName(""));
}

struct Known {
    fs::path path;
    Place place;
    AgentId agent = AgentId::other;
};

TEST(InstallLocations, KnownFoldersDecide) {
    const auto folders = knownFolders();
    const auto& home = folders.home;
    std::vector<Known> cases{
        {home / ".vscode/extensions/anthropic.claude-code-2.1.0-x/resources/native-binary/claude", Place::installed, AgentId::claude},
        {home / ".vscode/extensions/openai.chatgpt-26.1/bin/any-x64/codex", Place::installed, AgentId::codex},
        {home / ".cursor/extensions/anthropic.claude-code-2.1.0-x/resources/native-binary/claude", Place::installed, AgentId::claude},
        {home / ".codex/packages/standalone/releases/1.0-x/bin/codex", Place::installed, AgentId::codex},
        {home / ".opencode/bin/opencode", Place::installed, AgentId::openCode},
        {home / ".local/bin/copilot", Place::installed, AgentId::copilot},
        // A package that nothing on the search path refers to
        {home / "project/node_modules/@openai/codex/bin/codex", Place::package, AgentId::codex},
        {home / "project/node_modules/opencode-ai/bin/opencode.exe", Place::package, AgentId::openCode},
        // An unpacked archive that imitates an editor
        {home / "Downloads/extensions/anthropic.claude-code-2.1.0-x/resources/native-binary/claude", Place::elsewhere},
        {home / "Downloads/.vscode/extensions/openai.chatgpt-26.1/bin/any-x64/codex", Place::elsewhere},
        // The name of another agent, a folder inside, a sibling and a similar folder
        {home / ".opencode/bin/claude", Place::elsewhere},
        {home / ".opencode/bin/copy/opencode", Place::elsewhere},
        {home / ".opencode/bin2/opencode", Place::elsewhere},
        {home / "x/.opencode/bin/opencode", Place::elsewhere},
        {home / "project/node_modules/claude/bin/claude", Place::elsewhere},
        {home / "project/node_modules/@openai/codex/bin/claude", Place::elsewhere},
        {home / "node_modules/claude", Place::elsewhere},
        {home / ".opencode/bin/../bin/opencode", Place::elsewhere},
        {home / ".codex/packages/../codex", Place::elsewhere},
        {".opencode/bin/opencode", Place::elsewhere},
        {"claude", Place::elsewhere},
        {"", Place::elsewhere},
        {home, Place::elsewhere},
        {elsewhere("claude"), Place::elsewhere},
#ifdef _WIN32
        {"C:/Profiles/dev/.local/bin/claude.exe", Place::installed, AgentId::claude},
        {"c:\\profiles\\DEV\\.LOCAL\\bin\\Claude.exe", Place::installed, AgentId::claude},
        {"C:/Profiles/dev/.local/bin/claude.exe.old.1764800000000", Place::installed, AgentId::claude},
        {"C:/Profiles/dev2/.local/bin/claude.exe", Place::elsewhere},
        {"D:/Profiles/dev/.local/bin/claude.exe", Place::elsewhere},
        {"C:/Profiles/dev/AppData/Roaming/npm/node_modules/@anthropic-ai/claude-code/bin/claude.exe", Place::installed, AgentId::claude},
        {"C:/Profiles/dev/AppData/Roaming/npm/node_modules/@openai/codex/node_modules/@openai/codex-win32-x64/vendor/x/bin/codex.exe",
         Place::installed, AgentId::codex},
        {"C:/Profiles/dev/AppData/Local/Microsoft/WinGet/Packages/OpenAI.Codex_Microsoft.Winget.Source_8wekyb3d8bbwe/codex-x86_64-pc-windows-msvc.exe",
         Place::installed, AgentId::codex},
        {"C:/Profiles/dev/AppData/Roaming/Claude/claude-code/2.1.0/abc/claude.exe", Place::installed, AgentId::claude},
        {"C:/Program Files/WindowsApps/Claude_1.0_x64__pzs8sxrjxfjjc/app/Claude.exe", Place::otherProduct, AgentId::claude},
        {"C:/Program Files/WindowsApps/OpenAI.Codex_1.0_x64__2p2nqsd0c76g0/app/Codex.exe", Place::otherProduct, AgentId::codex},
        {"C:/Program Files/WindowsApps/OpenAI.Codex_1.0_x64__2p2nqsd0c76g0/app/resources/codex.exe", Place::installed, AgentId::codex},
#else
        {"/profiles/dev/.local/share/claude/versions/2.1.0", Place::installed, AgentId::claude},
        {"/profiles/dev/.local/share/claude/versions/2.1.0/tool", Place::elsewhere},
        {"/profiles/dev/.LOCAL/share/claude/versions/2.1.0", Place::elsewhere},
        {"/profiles/dev/.npm-global/lib/node_modules/@anthropic-ai/claude-code/bin/claude.exe", Place::installed, AgentId::claude},
        {"/usr/lib/node_modules/@github/copilot-linux-x64/copilot", Place::installed, AgentId::copilot},
        {"/opt/lib/node_modules/@github/copilot-linux-x64/copilot", Place::package, AgentId::copilot},
        {"/usr/local/bin/copilot", Place::installed, AgentId::copilot},
#ifdef __APPLE__
        {"/Applications/Claude.app/Contents/MacOS/Claude", Place::otherProduct, AgentId::claude},
        {"/Applications/OpenCode.app/Contents/MacOS/OpenCode", Place::otherProduct, AgentId::openCode},
        {"/opt/homebrew/Caskroom/codex/1.0/codex", Place::installed, AgentId::codex},
#else
        {"/usr/bin/claude", Place::installed, AgentId::claude},
        {"/usr/bin/codex", Place::elsewhere},
#endif
#endif
    };
    for (const auto& known : cases) {
        const auto found = locate(known.path, folders);
        EXPECT_EQ(found.place, known.place) << known.path;
        EXPECT_EQ(found.agent, known.agent) << known.path;
        // Without folders, nothing below a profile can be confirmed.
        if (known.path.native().starts_with(home.native())) {
            EXPECT_NE(locate(known.path, {}).place, Place::installed);
        }
    }
}

TEST(AgentFinder, OnlyKnownLocationsConfirmAnAgent) {
    auto [table, finder] = setup({
        claude(10, 1, now - 3600 * perSecond),
        other(20, 1, now - 10 * perSecond, "claude"),
        {{30, 1, now - 60 * perSecond, "opencode"}, knownFolders().home / "x/node_modules/opencode-ai/bin/opencode"},
        {{40, 1, now - 60 * perSecond, "codex"}, {}},
        {{50, 1, 7, "copilot"}, {}, Access::denied},
        {{60, 1, 7, "gemini"}, {}, Access::gone},
        other(70, 1, 7),
        {{80, 1, 7, "codex"}, claudeProgram()}, // The name of one agent in the folder of another
    });
    const auto found = finder.find();
    EXPECT_TRUE(found.complete);
    std::map<std::uint32_t, std::pair<AgentId, Confidence>> seen;
    for (const auto& instance : found.instances) {
        seen[instance.key.id] = {instance.agent, instance.confidence};
        EXPECT_EQ(instance.processes, 1u);
        EXPECT_EQ(instance.state, RunState::running);
        EXPECT_EQ(instance.parent, 1u);
        // The system told nothing about two of them.
        EXPECT_EQ(instance.located, instance.key.id != 40 && instance.key.id != 50);
    }
    EXPECT_EQ(seen, (std::map<std::uint32_t, std::pair<AgentId, Confidence>>{
        {10, {AgentId::claude, Confidence::confirmed}}, {20, {AgentId::claude, Confidence::unknown}},
        {30, {AgentId::openCode, Confidence::probable}}, {40, {AgentId::codex, Confidence::unknown}},
        {50, {AgentId::copilot, Confidence::unknown}}, {80, {AgentId::codex, Confidence::unknown}}}));
    EXPECT_EQ(found.instances.front().age, seconds(3600));
    EXPECT_TRUE(found.instances.front().ageKnown);
}

TEST(AgentFinder, ProgramsOfOneAgentFormOneInstance) {
    auto [table, finder] = setup({
        claude(10, 1, 100), claude(11, 10, 200), claude(12, 11, 300),
        other(13, 10, 300), claude(14, 13, 400),    // Started by a tool of the agent, so a second one
        other(15, 10, 500, "claude"),               // An impostor started by the agent
        {{16, 10, 500, "codex"}, knownFolders().home / ".codex/packages/a/codex"},
    });
    const auto found = finder.find().instances;
    ASSERT_EQ(found.size(), 4u);
    EXPECT_EQ(found[0].key, (ProcessKey{10, 100}));
    EXPECT_EQ(found[0].processes, 3u);
    EXPECT_EQ(found[1].key, (ProcessKey{14, 400}));
    EXPECT_EQ(found[1].processes, 1u);
    EXPECT_EQ(found[2].confidence, Confidence::unknown);
    EXPECT_EQ(found[3].agent, AgentId::codex);
}

#if defined(_WIN32) || defined(__APPLE__)
TEST(AgentFinder, OtherProductsAreNotShown) {
#ifdef _WIN32
    const fs::path desktop = "C:/Program Files/WindowsApps/Claude_1.0_x64__pzs8sxrjxfjjc/app/Claude.exe";
#else
    const fs::path desktop = "/Applications/Claude.app/Contents/MacOS/Claude";
#endif
    auto [table, finder] = setup({{{10, 1, 100, "Claude"}, desktop}});
    EXPECT_TRUE(finder.find().instances.empty());
}
#endif

TEST(AgentFinder, ASurerChildDoesNotVouchForItsParent) {
    const auto package = knownFolders().home / "x/node_modules/@anthropic-ai/claude-code/bin/claude";
    auto [table, finder] = setup({{{10, 1, 100, "claude"}, package}, claude(11, 10, 200)});
    const auto found = finder.find().instances;
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].processes, 2u);
    EXPECT_EQ(found[0].confidence, Confidence::probable);
}

TEST(AgentFinder, ImpossibleParentsAreIgnored) {
    auto [table, finder] = setup({
        claude(10, 11, 100), claude(11, 10, 100), // A cycle
        claude(20, 20, 100),                      // Its own parent
        claude(30, 31, 100), claude(31, 1, 200),  // The parent is younger, so it reused the identifier
        claude(40, 999, 100),                     // The parent has ended
    });
    const auto found = finder.find().instances;
    const auto count = [&](std::uint32_t id) {
        return std::ranges::count(found, id, [](const AgentInstance& instance) { return instance.key.id; });
    };
    EXPECT_EQ(count(10) + count(11), 1);
    EXPECT_EQ(count(20), 1);
    EXPECT_EQ(count(30), 1);
    EXPECT_EQ(count(31), 1);
    EXPECT_EQ(count(40), 1);
    for (const std::uint32_t id : {10, 11, 20, 30, 31, 40, 999}) EXPECT_NO_THROW(static_cast<void>(finder.launcherOf(id)));
    EXPECT_FALSE(finder.launcherOf(20));
    EXPECT_FALSE(finder.launcherOf(30));
}

TEST(AgentFinder, AProgramThatReplacesItselfIsCheckedAgain) {
    // It keeps its identifier, its creation time and often its name.
    auto [table, finder] = setup({other(10, 1, 100, "claude")});
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::unknown);
    table->programs[0].path = claudeProgram();
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::confirmed);
    table->programs[0].path = elsewhere("claude");
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::unknown);
    table->programs[0] = {{10, 1, 100, "opencode"}, knownFolders().home / ".opencode/bin/opencode"};
    EXPECT_EQ(finder.find().instances.front().agent, AgentId::openCode);
}

TEST(AgentFinder, ProgramsFromBeforeAClockChangeStayListed) {
    // The clock was set back, so the program seems to come from the future.
    auto [table, finder] = setup({claude(10, 1, now + 3600 * perSecond), claude(20, 1, now)});
    const auto found = finder.find().instances;
    ASSERT_EQ(found.size(), 2u);
    EXPECT_FALSE(found[0].ageKnown);
    EXPECT_TRUE(found[1].ageKnown);
    EXPECT_EQ(found[1].age, seconds(0));

    EXPECT_TRUE(tookOver(11, 10, 12));
    EXPECT_TRUE(tookOver(12, 10, 12));
    EXPECT_FALSE(tookOver(10, 10, 12));
    EXPECT_FALSE(tookOver(13, 10, 12));
}

TEST(AgentFinder, WorksWithoutTimesInTheList) {
    auto [table, finder] = setup({claude(10, 1, 100), claude(11, 10, 200), claude(12, 11, 150),
                                  {{50, 1, 7, "copilot"}, {}, Access::denied}, other(70, 1, 7)});
    table->lazy = true;
    const auto found = finder.find().instances;
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].key, (ProcessKey{10, 100}));
    EXPECT_EQ(found[0].processes, 2u);
    EXPECT_EQ(found[1].key, (ProcessKey{12, 150})); // Older than its parent
    EXPECT_FALSE(found[2].ageKnown);
    EXPECT_EQ(found[2].confidence, Confidence::unknown);
    // Other programs are not opened.
    EXPECT_EQ(table->programReads, 4);
    EXPECT_EQ(table->creationReads, 0);
}

TEST(AgentFinder, FindsTheLauncherAmongTheAncestors) {
    for (const bool lazy : {false, true}) {
        auto [table, finder] = setup({
            other(1, 0, 1), claude(10, 1, 100), other(20, 10, 200, "bash"), other(30, 20, 300),
            other(40, 1, 100, "claude"), other(41, 40, 200), // Started by an impostor
            other(50, 1, 100), other(51, 50, 200),
            other(61, 10, 50),                               // Older than its parent
        });
        table->lazy = lazy;
        const auto launcher = finder.launcherOf(30);
        ASSERT_TRUE(launcher);
        EXPECT_EQ(launcher->agent, AgentId::claude);
        EXPECT_EQ(launcher->confidence, Confidence::confirmed);
        EXPECT_EQ(launcher->key, (ProcessKey{10, 100}));
        for (const std::uint32_t id : {1, 10, 41, 51, 61, 999}) EXPECT_FALSE(finder.launcherOf(id)) << id;
        // Only the path of a program with an agent's name is of interest.
        table->programReads = 0;
        EXPECT_FALSE(finder.launcherOf(51));
        EXPECT_EQ(table->programReads, 0);
    }
}

TEST(AgentFinder, LongChainsAreCutOff) {
    std::vector<Program> programs{claude(1, 0, 1)};
    for (std::uint32_t id = 2; id <= 2000; ++id) programs.push_back(other(id, id - 1, id));
    auto [table, finder] = setup(programs);
    EXPECT_TRUE(finder.launcherOf(1 + AgentFinder::longestChain));
    EXPECT_FALSE(finder.launcherOf(2 + AgentFinder::longestChain));
    EXPECT_FALSE(finder.launcherOf(2000));

    for (auto& program : programs) program = claude(program.entry.id, program.entry.parent, program.entry.created);
    table->programs = programs;
    std::uint32_t total = 0;
    for (const auto& instance : finder.find().instances) total += instance.processes;
    EXPECT_EQ(total, 2000u);
}

TEST(AgentFinder, ThousandsOfProgramsCostOneListAndFewReads) {
    std::vector<Program> programs;
    for (std::uint32_t id = 1; id <= 5000; ++id) {
        programs.push_back(id % 100 == 0 ? claude(id, 1, id) : other(id, id / 2, id));
    }
    auto [table, finder] = setup(std::move(programs));
    EXPECT_EQ(finder.find().instances.size(), 50u);
    EXPECT_EQ(finder.find().instances.size(), 50u);
    EXPECT_EQ(table->programReads, 100);
    EXPECT_EQ(finder.find(stoppedToken()).instances.size(), 0u);
}

TEST(AgentFinder, ComparesTwoResults) {
    auto [table, finder] = setup({claude(10, 1, 100), claude(20, 1, 100), claude(30, 1, 100)});
    const auto before = finder.find().instances;
    table->programs = {claude(20, 1, 100), claude(30, 1, 500), claude(40, 1, 600)};
    const auto after = finder.find().instances;
    const auto changes = compare(before, after);
    const auto keys = [](const std::vector<AgentInstance>& instances) {
        std::vector<ProcessKey> result;
        for (const auto& instance : instances) result.push_back(instance.key);
        return result;
    };
    EXPECT_EQ(keys(changes.started), (std::vector<ProcessKey>{{30, 500}, {40, 600}}));
    EXPECT_EQ(keys(changes.ended), (std::vector<ProcessKey>{{10, 100}, {30, 100}}));
    EXPECT_TRUE(compare(after, after).started.empty());
    EXPECT_EQ(compare({}, after).started.size(), 3u);
}

TEST(AgentFinder, CanBeLimitedToOneBranch) {
    auto table = std::make_unique<FixedTable>();
    table->programs = {claude(10, 1, 100), claude(20, 2, 100), other(30, 2, 100), claude(31, 30, 200),
                       claude(40, 41, 1), other(41, 40, 1)};
    AgentFinder finder(onlyDescendants(std::move(table), 2), knownFolders());
    const auto found = finder.find().instances;
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].key.id, 20u);
    EXPECT_EQ(found[1].key.id, 31u);
}

using CommandFolder = TemporaryDirectory;

TEST_F(CommandFolder, TheUsersOwnCommandIsProbable) {
    auto folders = knownFolders();
    folders.commands = {directory};
#ifdef _WIN32
    const auto program = directory / "opencode.exe";
#else
    const auto program = directory / "opencode";
#endif
    write(program, "x");
    write(directory / "other", "x");
    EXPECT_TRUE(isCommandTarget(program, AgentId::openCode, folders));
    EXPECT_FALSE(isCommandTarget(program, AgentId::claude, folders));
    EXPECT_FALSE(isCommandTarget(directory / "other", AgentId::openCode, folders));
    EXPECT_FALSE(isCommandTarget(program, AgentId::cursor, folders));

    auto [table, finder] = setup({{{10, 1, 100, "opencode"}, program}}, folders);
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::probable);
}

TEST_F(CommandFolder, IdentifiedLocationsAreRememberedWhileAProgramRuns) {
    auto folders = knownFolders();
    folders.commands = {directory};
#ifdef _WIN32
    const auto program = directory / "opencode.exe";
#else
    const auto program = directory / "opencode";
#endif
    write(program, "x");
    auto [table, finder] = setup({{{10, 1, 100, "opencode"}, program}}, folders);
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::probable);
    fs::remove(program);
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::probable);
    const auto programs = std::exchange(table->programs, {});
    EXPECT_TRUE(finder.find().instances.empty());
    table->programs = programs;
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::unknown);
    // The command returns after an update.
    write(program, "x");
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::probable);
}

TEST_F(CommandFolder, ARuntimeDoesNotProveAScriptAgent) {
    auto folders = knownFolders();
    folders.commands = {directory};
#ifdef _WIN32
    const fs::path python = "C:/Python/python.exe";
    write(directory / "aider.exe", "x");
#else
    const fs::path python = "/usr/bin/python3.12";
    write(directory / "aider", "x");
#endif
    // Any script can have this name, and the runtime does not tell which one it runs.
    auto [table, finder] = setup({{{10, 1, 100, "aider"}, python}}, folders);
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::unknown);
}

void setVariable(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    static_cast<void>(value ? ::setenv(name, value, 1) : ::unsetenv(name));
#endif
}

TEST(Environment, AnInvalidTestRootHidesEverything) {
    EXPECT_FALSE(testRoot());
    for (const auto& [value, root] : {std::pair("123", 123u), {"0", UINT32_MAX}, {"x", UINT32_MAX}, {"4294967296", UINT32_MAX}}) {
        setVariable("AUM_TEST_ROOT", value);
        EXPECT_EQ(testRoot(), root) << value;
    }
    setVariable("AUM_TEST_ROOT", "x");
    EXPECT_TRUE(localAgentFinder(knownFolders()).find().instances.empty());
    EXPECT_EQ(present(RunningAgents{}).notices, (std::vector<std::string>{"Test mode: other programs are hidden"}));
#ifndef _WIN32
    // Windows has no empty variables.
    setVariable("AUM_TEST_ROOT", "");
    EXPECT_EQ(testRoot(), UINT32_MAX);
#endif
    setVariable("AUM_TEST_ROOT", nullptr);
    EXPECT_FALSE(testRoot());
}

TEST(Environment, NumbersAreStrict) {
    const auto read = [](const char* value) {
        setVariable("AUM_TEST_NUMBER", value);
        return numberSetting("AUM_TEST_NUMBER");
    };
    EXPECT_EQ(read("4294967295"), 4294967295u);
    EXPECT_EQ(read("0"), 0u);
    for (const auto* value : {"4294967296", "-1", "+1", " 1", "1 ", "0x1", "", "99999999999999999999999999"}) {
        EXPECT_FALSE(read(value)) << value;
    }
}

// Real programs from here on. They are copies of a program that only waits for its input to end.
class RealPrograms : public TemporaryDirectory {
protected:
    InstallFolders folders;

    void SetUp() override {
        TemporaryDirectory::SetUp();
        folders.home = directory / "home";
        folders.codexHome = folders.home / ".codex";
#ifdef _WIN32
        SECURITY_ATTRIBUTES inherited{sizeof(inherited), nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        ASSERT_TRUE(CreatePipe(&read, &write, &inherited, 0));
        input_.reset(read);
        end_.reset(write);
        SetHandleInformation(write, HANDLE_FLAG_INHERIT, 0);
#else
        int ends[2];
        ASSERT_EQ(::pipe(ends), 0);
        input_.reset(ends[0]);
        end_.reset(ends[1]);
        ::fcntl(ends[1], F_SETFD, FD_CLOEXEC);
#endif
    }

    // Every program ends with its input.
    void TearDown() override {
        end_.reset();
        input_.reset();
#ifdef _WIN32
        for (const auto& process : started_) EXPECT_EQ(WaitForSingleObject(process.get(), 10'000), WAIT_OBJECT_0);
        started_.clear();
        // A child of a child has no handle here. Its file stays in use until it has ended.
        std::error_code error;
        for (int i = 0; i < 100 && fs::remove_all(directory / "home", error) == static_cast<std::uintmax_t>(-1); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
#else
        for (const auto process : started_) EXPECT_EQ(::waitpid(process, nullptr, 0), process);
#endif
        TemporaryDirectory::TearDown();
    }

    static fs::path install(const fs::path& program) {
        fs::create_directories(program.parent_path());
        fs::copy_file(AUM_WAITING_PROGRAM, program);
        return program;
    }

    // Starts the first program, which starts the second one, and so on.
    void start(const std::vector<fs::path>& programs) {
#ifdef _WIN32
        std::wstring line;
        for (const auto& program : programs) line += L'"' + program.native() + L"\" ";
        STARTUPINFOW info{};
        info.cb = sizeof(info);
        info.dwFlags = STARTF_USESTDHANDLES;
        info.hStdInput = input_.get();
        PROCESS_INFORMATION process{};
        ASSERT_TRUE(CreateProcessW(programs.front().c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                   nullptr, nullptr, &info, &process));
        CloseHandle(process.hThread);
        started_.emplace_back(process.hProcess);
#else
        std::vector<std::string> texts(programs.begin(), programs.end());
        std::vector<char*> arguments;
        for (auto& text : texts) arguments.push_back(text.data());
        arguments.push_back(nullptr);
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, input_.get(), 0);
        pid_t process = 0;
        ASSERT_EQ(posix_spawn(&process, arguments[0], &actions, nullptr, arguments.data(), environ), 0);
        posix_spawn_file_actions_destroy(&actions);
        started_.push_back(process);
#endif
    }

#ifndef _WIN32
    [[nodiscard]] pid_t started() const { return started_.back(); }
#endif

    static std::uint32_t self() {
#ifdef _WIN32
        return GetCurrentProcessId();
#else
        return static_cast<std::uint32_t>(::getpid());
#endif
    }

#ifdef __linux__
    // Starts the program with its own view of the file system, like a container does. When
    // `source` is given, `folder` shows its content there. False when the system forbids it.
    bool startInContainer(const fs::path& program, const fs::path& source = {}, const fs::path& folder = {}) {
        int result[2];
        if (::pipe2(result, O_CLOEXEC) != 0) return false;
        const auto process = ::fork();
        if (process == 0) {
            const bool ready = ::unshare(CLONE_NEWUSER | CLONE_NEWNS) == 0 &&
                               ::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) == 0 &&
                               (source.empty() || ::mount(source.c_str(), folder.c_str(), nullptr, MS_BIND, nullptr) == 0) &&
                               ::dup2(input_.get(), 0) == 0;
            if (ready) ::execl(program.c_str(), program.c_str(), nullptr);
            const char failed = 1;
            static_cast<void>(!::write(result[1], &failed, 1));
            ::_exit(1);
        }
        ::close(result[1]);
        const Descriptor answer(result[0]);
        started_.push_back(process);
        // The pipe closes without an answer when the program was started.
        char failed = 0;
        return process > 0 && ::read(answer.get(), &failed, 1) == 0;
    }
#endif

    // Programs need a moment to appear.
    static bool eventually(const std::function<bool()>& check) {
        for (int i = 0; i < 200; ++i) {
            if (check()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    }

private:
#ifdef _WIN32
    using Handle = Unique<Closing<HANDLE, CloseHandle>>;
    std::vector<Handle> started_;
#else
    using Handle = Descriptor;
    std::vector<pid_t> started_;
#endif
    Handle input_, end_;
};

TEST_F(RealPrograms, AreFoundIdentifiedAndGrouped) {
    const auto agent = install(claudeProgram(folders));
#ifdef _WIN32
    const auto& command = agent;
    const auto impostor = install(directory / "home/downloads/codex.exe");
    const auto tool = install(directory / "home/tools/tool.exe");
#else
    // The installer links the command to the current version.
    const auto command = folders.home / ".local/bin/claude";
    fs::create_directories(command.parent_path());
    fs::create_symlink(agent, command);
    const auto impostor = install(directory / "home/downloads/codex");
    const auto tool = install(directory / "home/tools/tool");
#endif
    start({command, command, tool});
    start({impostor});
    AgentFinder finder(onlyDescendants(systemProcesses(), self()), folders);
    std::vector<AgentInstance> found;
    ASSERT_TRUE(eventually([&] {
        found = finder.find().instances;
        return found.size() == 2 && found[0].processes + found[1].processes == 3;
    }));
    const auto real = std::ranges::find(found, AgentId::claude, &AgentInstance::agent);
    ASSERT_NE(real, found.end());
    EXPECT_EQ(real->confidence, Confidence::confirmed);
    EXPECT_EQ(real->processes, 2u);
    EXPECT_EQ(real->parent, self());
    EXPECT_TRUE(real->ageKnown);
    EXPECT_LT(real->age, seconds(60));
    const auto fake = std::ranges::find(found, AgentId::codex, &AgentInstance::agent);
    ASSERT_NE(fake, found.end());
    EXPECT_EQ(fake->confidence, Confidence::unknown);

    // The tool knows which agent started it.
    const auto system = systemProcesses();
    std::uint32_t id = 0;
    ASSERT_TRUE(eventually([&] {
        for (const auto& entry : onlyDescendants(systemProcesses(), self())->list({}).entries) {
            if (entry.name == tool.filename().string()) id = entry.id;
        }
        return id != 0;
    }));
    AgentFinder everything(systemProcesses(), folders);
    const auto launcher = everything.launcherOf(id);
    ASSERT_TRUE(launcher);
    EXPECT_EQ(launcher->agent, AgentId::claude);
    EXPECT_EQ(launcher->confidence, Confidence::confirmed);
}

#ifdef __linux__
TEST_F(RealPrograms, AnUpdateKeepsTheIdentityOfARunningAgent) {
    const auto agent = install(folders.home / ".opencode/bin/opencode");
    start({agent});
    AgentFinder finder(onlyDescendants(systemProcesses(), self()), folders);
    ASSERT_TRUE(eventually([&] { return finder.find().instances.size() == 1; }));
    fs::remove(agent);
    AgentFinder later(onlyDescendants(systemProcesses(), self()), folders);
    const auto found = later.find().instances;
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].confidence, Confidence::confirmed);
}
#endif

#ifdef __linux__
TEST_F(RealPrograms, APathInsideAContainerIsNotTrusted) {
    const auto agent = folders.home / ".opencode/bin/opencode";
    const auto impostor = install(directory / "home/image/opencode");
    fs::create_directories(agent.parent_path());
    if (!startInContainer(agent, impostor.parent_path(), agent.parent_path())) {
        GTEST_SKIP() << "This system does not let users create containers";
    }
    // A program outside can be started from the file system of the container.
    AgentFinder finder(onlyDescendants(systemProcesses(), self()), folders);
    start({"/proc/" + std::to_string(started()) + "/root" + agent.string()});
    std::vector<AgentInstance> found;
    const auto count = [&](std::size_t expected) {
        return eventually([&] {
            found = finder.find().instances;
            return found.size() == expected;
        });
    };
    const auto nothingKnown = [&] {
        return std::ranges::all_of(found, [](const AgentInstance& each) {
            return each.confidence == Confidence::unknown && !each.located;
        });
    };
    ASSERT_TRUE(count(2));
    EXPECT_TRUE(nothingKnown());
    fs::remove(impostor);
    ASSERT_TRUE(count(2));
    EXPECT_TRUE(nothingKnown());

    // The same file inside and outside
    install(agent);
    ASSERT_TRUE(startInContainer(agent));
    ASSERT_TRUE(count(3));
    EXPECT_EQ(std::ranges::count(found, Confidence::confirmed, &AgentInstance::confidence), 1);
}

TEST_F(RealPrograms, AVeryLongPathDoesNotHideAProgram) {
    const auto before = fs::current_path();
    const auto folder = directory / "home";
    fs::create_directories(folder);
    fs::current_path(folder);
    // Longer than the system can report
    const std::string name(250, 'x');
    for (int i = 0; i < 20; ++i) {
        ASSERT_EQ(::mkdir(name.c_str(), 0700), 0);
        ASSERT_EQ(::chdir(name.c_str()), 0);
    }
    fs::copy_file(AUM_WAITING_PROGRAM, "codex");
    start({"./codex"});
    AgentFinder finder(onlyDescendants(systemProcesses(), self()), folders);
    const bool found = eventually([&] { return finder.find().instances.size() == 1; });
    fs::current_path(before);
    ASSERT_TRUE(found);
    EXPECT_EQ(finder.find().instances.front().confidence, Confidence::unknown);
    EXPECT_FALSE(finder.find().instances.front().located);
}
#endif

TEST_F(RealPrograms, TheSystemListContainsThisProgram) {
    const auto table = systemProcesses();
    const auto list = table->list({});
    EXPECT_TRUE(list.complete);
    const auto own = std::ranges::find(list.entries, self(), &ProcessEntry::id);
    ASSERT_NE(own, list.entries.end());
    const auto details = table->details(*own, list, Detail::program);
    EXPECT_EQ(details.access, Access::granted);
    EXPECT_NE(details.created, 0u);
    EXPECT_LE(details.created, list.taken);
    EXPECT_LT((list.taken - details.created) / list.unitsPerSecond, 3600u);
    EXPECT_TRUE(details.program.is_absolute());
    EXPECT_TRUE(details.program.filename().string().starts_with("usage_tests"));
    EXPECT_TRUE(table->details(*own, list, Detail::creation).program.empty());

    // The identifier now stands for another program.
    auto reused = *own;
    auto earlier = list;
    reused.created = 1;
    earlier.taken = 1;
    EXPECT_EQ(table->details(reused, earlier, Detail::program).access, Access::gone);
    reused.id = 0xFFFFFFF0;
    EXPECT_EQ(table->details(reused, list, Detail::program).access, Access::gone);
}

} // namespace
} // namespace aum::test
