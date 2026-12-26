#include "collectors/readers.h"
#include "platform/local_file.h"

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <limits>
#include <set>

namespace aum {
namespace {
using Json = nlohmann::json;
constexpr int maxDepth = 32;
constexpr std::size_t maxEvents = 100000;

struct InvalidCache {};

// Accept an ISO calendar date only. Never copy other cache strings to the UI.
std::string cacheDate(const Json& root) {
    const auto date = root.find("lastComputedDate");
    if (date == root.end() || !date->is_string()) {
        return {};
    }
    const auto& s = date->get_ref<const std::string&>();
    if (s.size() != 10 || s[4] != '-' || s[7] != '-' ||
        s.find_first_not_of("0123456789", 0) != 4 ||
        s.find_first_not_of("0123456789", 5) != 7 ||
        s.find_first_not_of("0123456789", 8) != std::string::npos) {
        return {};
    }
    using namespace std::chrono;
    const auto value = year{std::stoi(s.substr(0, 4))} / std::stoi(s.substr(5, 2)) / std::stoi(s.substr(8));
    return value.ok() ? s : std::string{};
}

Usage aggregate(const Json& root) {
    if (!root.is_object()) {
        return Usage{Status::incompatible};
    }
    const auto models = root.find("modelUsage");
    if (models == root.end() || !models->is_object()) {
        return Usage{Status::incompatible};
    }

    Usage usage{Status::ready};
    usage.asOf = cacheDate(root);
    constexpr std::pair<const char*, Metric> counters[] = {
        {"inputTokens", Metric::input},
        {"outputTokens", Metric::output},
        {"cacheReadInputTokens", Metric::cacheRead},
        {"cacheCreationInputTokens", Metric::cacheWrite},
        {"webSearchRequests", Metric::searches},
    };
    for (const auto& [key, metric] : counters) {
        std::uint64_t total = 0;
        std::size_t seen = 0;
        for (const auto& model : *models) {
            if (!model.is_object()) {
                throw InvalidCache{};
            }
            const auto field = model.find(key);
            if (field == model.end()) {
                continue;
            }
            if (!field->is_number_unsigned()) {
                throw InvalidCache{};
            }
            const auto value = field->get<std::uint64_t>();
            if (value > std::numeric_limits<std::uint64_t>::max() - total) {
                throw InvalidCache{};
            }
            total += value;
            ++seen;
        }
        // Never present a sum covering only a subset of the models.
        if (seen != 0 && seen == models->size()) {
            usage.metrics.push_back({metric, total});
        } else if (seen != 0 || metric == Metric::input || metric == Metric::output) {
            usage.status = Status::partial;
        }
    }
    for (const auto& [key, metric] : {std::pair{"totalSessions", Metric::sessions},
                                     std::pair{"totalMessages", Metric::messages}}) {
        const auto field = root.find(key);
        if (field != root.end()) {
            if (!field->is_number_unsigned()) {
                throw InvalidCache{};
            }
            usage.metrics.push_back({metric, field->get<std::uint64_t>()});
        }
    }
    if (usage.metrics.empty()) {
        usage.status = Status::empty;
    }
    return usage;
}
} // namespace

Usage readClaude(const std::filesystem::path& file) {
    if (const auto status = sourceStatus(file); status != Status::ready) return Usage{status};
    const auto contents = readCacheFile(file);
    if (!contents) return Usage{Status::inaccessible};
    if (contents->find('\0') != std::string::npos) {
        return Usage{Status::incompatible};
    }

    std::array<std::set<std::string>, maxDepth + 2> keys;
    std::size_t events = 0;
    auto check = [&](int depth, Json::parse_event_t event, Json& parsed) {
        if (++events > maxEvents || depth < 0 || depth > maxDepth) {
            throw InvalidCache{};
        }
        if (event == Json::parse_event_t::object_start) {
            keys[depth + 1].clear();
        } else if (event == Json::parse_event_t::key &&
                   !keys[depth].insert(parsed.get_ref<const std::string&>()).second) {
            throw InvalidCache{};
        }
        return true;
    };
    try {
        return aggregate(Json::parse(*contents, check));
    } catch (const Json::exception&) {
        // Parser diagnostics can contain fragments of the input.
        return Usage{Status::incompatible};
    } catch (const InvalidCache&) {
        return Usage{Status::incompatible};
    }
}

} // namespace aum
