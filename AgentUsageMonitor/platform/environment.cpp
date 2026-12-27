#include "platform/environment.h"
#include "platform/local_file.h"

#include <cstdlib>
#include <memory>
#include <set>

namespace aum {
namespace {
namespace fs = std::filesystem;
using Native = fs::path::string_type;

std::optional<Native> variable(const char* key) {
#ifdef _WIN32
    wchar_t* buffer = nullptr;
    if (_wdupenv_s(&buffer, nullptr, fs::path(key).c_str()) != 0 || !buffer) {
        return std::nullopt;
    }
    std::unique_ptr<wchar_t, decltype(&std::free)> value(buffer, std::free);
    return value.get();
#else
    const auto* value = std::getenv(key);
    return value ? std::optional<Native>(value) : std::nullopt;
#endif
}

Native environment(const char* key) { return variable(key).value_or(Native{}); }
} // namespace

fs::path folderSetting(const char* name, const fs::path& fallback) {
    const fs::path path = environment(name);
    if (path.empty()) {
        return fallback;
    }
    return usablePath(path) ? path : fs::path{};
}

bool isSet(const char* name) { return variable(name).has_value(); }

std::optional<std::uint32_t> numberSetting(const char* name) {
    const auto text = environment(name);
    std::uint64_t value = 0;
    for (const auto c : text) {
        if (c < '0' || c > '9') return std::nullopt;
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
        if (value > UINT32_MAX) return std::nullopt;
    }
    return text.empty() ? std::nullopt : std::optional(static_cast<std::uint32_t>(value));
}

fs::path homeFolder() {
#ifdef _WIN32
    return folderSetting("USERPROFILE");
#else
    return folderSetting("HOME");
#endif
}

fs::path under(const fs::path& base, const fs::path& child) {
    return base.empty() ? fs::path{} : base / child;
}

std::vector<fs::path> commandFolders() {
    std::vector<fs::path> result;
    const auto home = homeFolder();
#ifdef _WIN32
    constexpr auto separator = L';';
#else
    constexpr auto separator = ':';
#endif
    std::set<Native> seen;
    auto append = [&](fs::path directory) {
        directory.make_preferred();
        if (usablePath(directory) && seen.insert(directory.native()).second) {
            result.push_back(std::move(directory));
        }
    };

    const auto path = environment("PATH");
    for (Native::size_type start = 0; start < path.size();) {
        const auto end = path.find(separator, start);
        auto entry = path.substr(start, end - start);
#ifdef _WIN32
        if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"') {
            entry = entry.substr(1, entry.size() - 2);
        }
#endif
        append(entry);
        if (end == Native::npos) {
            break;
        }
        start = end + 1;
    }
    append(under(home, ".local/bin"));
    append(under(home, ".opencode/bin"));
    append(under(home, ".npm-global/bin"));
#ifdef _WIN32
    append(under(folderSetting("APPDATA"), "npm"));
    append(under(folderSetting("LOCALAPPDATA"), "Microsoft/WinGet/Links"));
#else
    append("/usr/local/bin");
    append("/usr/bin");
#ifdef __APPLE__
    append("/opt/homebrew/bin");
#endif
#endif
    return result;
}

} // namespace aum
