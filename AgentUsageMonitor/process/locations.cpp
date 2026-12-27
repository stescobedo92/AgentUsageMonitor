#include "process/locations.h"
#include "platform/environment.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace aum {
namespace {
namespace fs = std::filesystem;
using Native = fs::path::string_type;
using NativeView = std::basic_string_view<fs::path::value_type>;

#ifdef _WIN32
constexpr NativeView separators = L"\\/";
#else
constexpr NativeView separators = "/";
#endif

// Not needed where names are case-sensitive.
[[maybe_unused]] constexpr char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

struct Name {
    std::string_view text;
    AgentId agent;
};
// Sorted, in lower case and without ".exe".
constexpr std::array names{
    Name{"aider", AgentId::aider},
    Name{"claude", AgentId::claude},
    Name{"codex", AgentId::codex},
    Name{"codex-aarch64-pc-windows-msvc", AgentId::codex}, // WinGet keeps the name of the download
    Name{"codex-x86_64-pc-windows-msvc", AgentId::codex},
    Name{"copilot", AgentId::copilot},
    Name{"gemini", AgentId::gemini},
    Name{"opencode", AgentId::openCode},
};
static_assert(std::ranges::is_sorted(names, {}, &Name::text));

enum class Root : std::uint8_t { home, codexHome, localData, roamingData, programFiles, system };

// How the program's file must be named.
enum class File : std::uint8_t {
    command, // Like the agent's command
    version, // Any name, directly in the folder. The installer uses the version number.
};

struct Rule {
    AgentId agent;
    Root root;
    // Folders below the root. A star matches any text inside one folder name.
    std::string_view folder;
    Place place = Place::installed;
    File file = File::command;
    // False when other programs share the folder, so subfolders do not count.
    bool nested = true;
};

// The first match counts. Sources: docs/analysis/install-locations.md
constexpr std::array rules{
    // Different programs with the same file name
#ifdef _WIN32
    Rule{AgentId::codex, Root::programFiles, "WindowsApps/OpenAI.Codex_*/app/resources"},
    Rule{AgentId::codex, Root::programFiles, "WindowsApps/OpenAI.Codex_*", Place::otherProduct},
    Rule{AgentId::claude, Root::programFiles, "WindowsApps/Claude_*", Place::otherProduct},
    Rule{AgentId::claude, Root::localData, "AnthropicClaude", Place::otherProduct},
    Rule{AgentId::copilot, Root::localData, "Programs/Microsoft VS Code*", Place::otherProduct},
    Rule{AgentId::copilot, Root::programFiles, "Microsoft VS Code*", Place::otherProduct},
#elif defined(__APPLE__)
    Rule{AgentId::claude, Root::system, "Applications/Claude.app", Place::otherProduct},
    Rule{AgentId::openCode, Root::system, "Applications/OpenCode.app", Place::otherProduct},
#endif

    // Extensions of Visual Studio Code and similar editors contain the real agent
    Rule{AgentId::claude, Root::home, ".vscode*/extensions/anthropic.claude-code-*/resources/native-binary"},
    Rule{AgentId::claude, Root::home, ".cursor*/extensions/anthropic.claude-code-*/resources/native-binary"},
    Rule{AgentId::claude, Root::home, ".windsurf*/extensions/anthropic.claude-code-*/resources/native-binary"},
    Rule{AgentId::codex, Root::home, ".vscode*/extensions/openai.chatgpt-*/bin"},
    Rule{AgentId::codex, Root::home, ".cursor*/extensions/openai.chatgpt-*/bin"},
    Rule{AgentId::codex, Root::home, ".windsurf*/extensions/openai.chatgpt-*/bin"},

    // Official installers
    Rule{AgentId::codex, Root::codexHome, "packages"},
    Rule{AgentId::openCode, Root::home, ".opencode/bin", Place::installed, File::command, false},
    Rule{AgentId::copilot, Root::home, ".local/bin", Place::installed, File::command, false},
#ifdef _WIN32
    Rule{AgentId::claude, Root::home, ".local/bin", Place::installed, File::command, false},
    Rule{AgentId::aider, Root::home, ".local/bin", Place::installed, File::command, false},
    Rule{AgentId::claude, Root::roamingData, "Claude/claude-code"},
    Rule{AgentId::claude, Root::localData, "Packages/Claude_*/LocalCache/Roaming/Claude/claude-code"},
    Rule{AgentId::codex, Root::localData, "Programs/OpenAI/Codex"},
    Rule{AgentId::codex, Root::localData, "OpenAI/Codex/bin"},
    Rule{AgentId::copilot, Root::localData, "GitHubCopilotCLI"},
    Rule{AgentId::aider, Root::roamingData, "uv/tools/aider-chat"},
    // Package managers
    Rule{AgentId::claude, Root::localData, "Microsoft/WinGet/Packages/Anthropic.ClaudeCode_*"},
    Rule{AgentId::codex, Root::localData, "Microsoft/WinGet/Packages/OpenAI.Codex_*"},
    Rule{AgentId::openCode, Root::localData, "Microsoft/WinGet/Packages/Anomaly.OpenCode_*"},
    Rule{AgentId::copilot, Root::localData, "Microsoft/WinGet/Packages/GitHub.Copilot_*"},
    Rule{AgentId::openCode, Root::home, "scoop/apps/opencode"},
#else
    Rule{AgentId::claude, Root::home, ".local/share/claude/versions", Place::installed, File::version, false},
    Rule{AgentId::copilot, Root::system, "usr/local/bin", Place::installed, File::command, false},
#ifdef __APPLE__
    Rule{AgentId::claude, Root::home, ".local/share/claude/ClaudeCode.app"},
    Rule{AgentId::claude, Root::home, "Library/Application Support/Claude/claude-code"},
    Rule{AgentId::codex, Root::system, "Applications/ChatGPT.app/Contents/Resources"},
    Rule{AgentId::claude, Root::system, "opt/homebrew/Caskroom/claude-code*"},
    Rule{AgentId::codex, Root::system, "opt/homebrew/Caskroom/codex"},
    Rule{AgentId::copilot, Root::system, "opt/homebrew/Caskroom/copilot-cli*"},
    Rule{AgentId::openCode, Root::system, "opt/homebrew/Cellar/opencode*"},
    Rule{AgentId::claude, Root::system, "usr/local/Caskroom/claude-code*"},
    Rule{AgentId::codex, Root::system, "usr/local/Caskroom/codex"},
    Rule{AgentId::copilot, Root::system, "usr/local/Caskroom/copilot-cli*"},
    Rule{AgentId::openCode, Root::system, "usr/local/Cellar/opencode*"},
#else
    Rule{AgentId::claude, Root::system, "usr/bin", Place::installed, File::command, false},
    Rule{AgentId::codex, Root::system, "usr/lib/chatgpt/resources"},
    Rule{AgentId::claude, Root::system, "home/linuxbrew/.linuxbrew/Caskroom/claude-code*"},
    Rule{AgentId::codex, Root::system, "home/linuxbrew/.linuxbrew/Caskroom/codex"},
    Rule{AgentId::copilot, Root::system, "home/linuxbrew/.linuxbrew/Caskroom/copilot-cli*"},
    Rule{AgentId::openCode, Root::system, "home/linuxbrew/.linuxbrew/Cellar/opencode*"},
#endif
#endif
};

struct Package {
    AgentId agent;
    std::string_view folder; // Below node_modules
};
constexpr std::array packages{
    Package{AgentId::claude, "@anthropic-ai/claude-code*"},
    Package{AgentId::codex, "@openai/codex*"},
    Package{AgentId::openCode, "@opencode/cli*"},
    Package{AgentId::openCode, "opencode-ai"},
    Package{AgentId::copilot, "@github/copilot*"},
};

bool sameCharacter(fs::path::value_type a, fs::path::value_type b) noexcept {
#ifdef _WIN32
    // Windows compares file names without case. Only names within the rules matter here.
    const auto fold = [](wchar_t c) { return c < 0x80 ? static_cast<wchar_t>(lower(static_cast<char>(c))) : c; };
    return fold(a) == fold(b);
#else
    return a == b;
#endif
}

bool sameText(NativeView a, NativeView b) noexcept {
#ifdef _WIN32
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
#else
    return a == b;
#endif
}

// Matches one folder name with at most one star.
bool matches(NativeView name, std::string_view pattern) {
    const auto equal = [](NativeView text, std::string_view part) {
        return std::ranges::equal(text, part, [](auto a, char b) { return sameCharacter(a, static_cast<decltype(a)>(b)); });
    };
    const auto star = pattern.find('*');
    if (star == std::string_view::npos) return equal(name, pattern);
    const auto head = pattern.substr(0, star);
    const auto tail = pattern.substr(star + 1);
    return name.size() >= head.size() + tail.size() && equal(name.substr(0, head.size()), head) &&
           equal(name.substr(name.size() - tail.size()), tail);
}

using Parts = std::span<const NativeView>;

// How many folders of the path the pattern covers. 0 when it does not match.
std::size_t matchFolders(Parts path, std::string_view pattern) {
    std::size_t count = 0;
    while (!pattern.empty()) {
        const auto end = std::min(pattern.find('/'), pattern.size());
        if (count == path.size() || !matches(path[count], pattern.substr(0, end))) return 0;
        ++count;
        pattern.remove_prefix(std::min(end + 1, pattern.size()));
    }
    return count;
}

std::vector<NativeView> split(NativeView path) {
    std::vector<NativeView> parts;
    while (!path.empty()) {
        const auto end = std::min(path.find_first_of(separators), path.size());
        if (end > 0) parts.push_back(path.substr(0, end));
        path.remove_prefix(std::min(end + 1, path.size()));
    }
    return parts;
}

// The part of the path below the folder. Empty when it is not inside.
Parts below(Parts path, const fs::path& folder) {
    if (folder.empty()) return {};
    const auto parent = split(folder.native());
    if (parent.size() >= path.size() || !std::ranges::equal(parent, path.first(parent.size()), sameText)) return {};
    return path.subspan(parent.size());
}

std::optional<AgentId> agentOfFile(NativeView file) {
    std::string name;
    for (const auto c : file) {
        if (c < 0 || static_cast<std::make_unsigned_t<fs::path::value_type>>(c) >= 0x80) return std::nullopt;
        name += static_cast<char>(c);
    }
    return agentNamed(name);
}

// Folders that contain node_modules for the commands in this folder.
bool holdsModules(Parts path, std::size_t depth, const InstallFolders& folders) {
    return std::ranges::any_of(folders.commands, [&](const fs::path& commands) {
#ifdef _WIN32
        const auto folder = split(commands.native());
        return folder.size() == depth && std::ranges::equal(folder, path.first(depth), sameText);
#else
        const auto modules = commands.parent_path() / "lib";
        const auto folder = split(modules.native());
        return folder.size() == depth && std::ranges::equal(folder, path.first(depth), sameText);
#endif
    });
}

Location locatePackage(Parts path, AgentId agent, const InstallFolders& folders) {
    bool outermost = true;
    for (auto i = 0uz; i + 1 < path.size(); ++i) {
        if (!matches(path[i], "node_modules")) continue;
        const auto found = std::ranges::find_if(packages, [&](const Package& package) {
            const auto count = matchFolders(path.subspan(i + 1), package.folder);
            return package.agent == agent && count > 0 && i + 1 + count < path.size();
        });
        // Only the outermost folder tells who installed the package.
        if (found != packages.end()) {
            return {outermost && holdsModules(path, i, folders) ? Place::installed : Place::package, agent};
        }
        outermost = false;
    }
    return {};
}
} // namespace

InstallFolders localInstallFolders() {
    InstallFolders folders;
    folders.home = homeFolder();
    folders.codexHome = folderSetting("CODEX_HOME", under(folders.home, ".codex"));
#ifdef _WIN32
    folders.localData = folderSetting("LOCALAPPDATA");
    folders.roamingData = folderSetting("APPDATA");
    folders.programFiles = folderSetting("ProgramFiles");
#endif
    folders.commands = commandFolders();
    return folders;
}

InstallFolders resolve(InstallFolders folders) {
    const auto follow = [](fs::path& path) {
        std::error_code error;
        if (path.empty()) return;
        if (auto real = fs::canonical(path, error); !error) path = std::move(real);
    };
    for (auto* folder : {&folders.home, &folders.codexHome, &folders.localData, &folders.roamingData, &folders.programFiles}) {
        follow(*folder);
    }
    std::ranges::for_each(folders.commands, follow);
    return folders;
}

std::optional<AgentId> agentNamed(std::string_view name) {
    constexpr std::string_view extension = ".exe";
    constexpr std::size_t longest = std::ranges::max(names, {}, [](const Name& n) { return n.text.size(); }).text.size();
    std::array<char, longest + extension.size()> buffer{};
#ifdef _WIN32
    // The updater of Claude Code renames the file of a running program.
    if (const auto old = name.find(".exe.old."); old != std::string_view::npos) name = name.substr(0, old);
#endif
    if (name.size() > buffer.size()) return std::nullopt;
#if defined(_WIN32) || defined(__APPLE__)
    std::ranges::transform(name, buffer.begin(), lower);
#else
    std::ranges::copy(name, buffer.begin());
#endif
    std::string_view key(buffer.data(), name.size());
    if (key.ends_with(extension)) key.remove_suffix(extension.size());
    const auto found = std::ranges::lower_bound(names, key, {}, &Name::text);
    return found != names.end() && found->text == key ? std::optional(found->agent) : std::nullopt;
}

bool isGenericName([[maybe_unused]] std::string_view name) {
#ifdef _WIN32
    return false;
#else
    // GitHub Copilot CLI contains Node, which renames the first thread on Linux.
    if (name == "MainThread" || name == "node-MainThread") return true;
    // Claude Code runs from a file that is named like its version.
    return name.contains('.') && name.find_first_not_of("0123456789.") == std::string_view::npos;
#endif
}

Location locate(const fs::path& program, const InstallFolders& folders) {
    const auto parts = split(program.native());
    if (!program.is_absolute() || parts.size() < 2) return {};
    // The system never reports such a path, so nothing may depend on it.
    if (std::ranges::any_of(parts, [](NativeView part) { return matches(part, ".") || matches(part, ".."); })) return {};
    const Parts path = parts;
    const auto named = agentOfFile(path.back());
    const std::array roots{below(path, folders.home), below(path, folders.codexHome), below(path, folders.localData),
                           below(path, folders.roamingData), below(path, folders.programFiles), path};
    for (const auto& rule : rules) {
        if (rule.file == File::command && named != rule.agent) continue;
        const auto rest = roots[std::to_underlying(rule.root)];
        const auto count = matchFolders(rest, rule.folder);
        if (count == 0 || count >= rest.size()) continue;
        if (rule.nested || count + 1 == rest.size()) return {rule.place, rule.agent};
    }
    return named ? locatePackage(path, *named, folders) : Location{};
}

bool isCommandTarget(const fs::path& program, AgentId agent, const InstallFolders& folders) {
    std::string command(agentInfo(agent).command);
    if (command.empty()) return false;
#ifdef _WIN32
    command += ".exe";
#endif
    return std::ranges::any_of(folders.commands, [&](const fs::path& folder) {
        std::error_code error;
        const auto target = fs::canonical(folder / command, error);
        return !error && sameText(target.native(), program.native());
    });
}

} // namespace aum
