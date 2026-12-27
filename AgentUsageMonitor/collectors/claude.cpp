#include "collectors/readers.h"
#include "platform/local_file.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <set>

namespace aum {
namespace {
using Json = nlohmann::json;
constexpr std::size_t maxDepth = 32;
constexpr std::size_t maxEvents = 100000;

// Accept an ISO calendar date only. Never copy other cache strings to the UI.
std::string calendarDate(const std::string& s) {
    constexpr auto digits = "0123456789";
    if (s.size() != 10 || s[4] != '-' || s[7] != '-' || s.find_first_not_of(digits, 0) != 4 ||
        s.find_first_not_of(digits, 5) != 7 || s.find_first_not_of(digits, 8) != std::string::npos) {
        return {};
    }
    using namespace std::chrono;
    const auto value = year{std::stoi(s.substr(0, 4))} / std::stoi(s.substr(5, 2)) / std::stoi(s.substr(8));
    return value.ok() ? s : std::string{};
}

struct Counter {
    std::string_view key;
    Metric metric{};
    bool perModel = false;
    std::uint64_t total = 0;
    std::size_t seen = 0;
};

// Adds the known counters while the parser streams the file, so no document is built and
// unknown values are dropped at once. Every callback returns false to reject the file.
// O(n log n) in the input because each object rejects repeated names with an ordered set.
class CacheTotals final : public nlohmann::json_sax<Json> {
public:
    [[nodiscard]] Usage result() const {
        if (!foundModels_) return Usage{Status::incompatible};
        Usage usage{Status::ready};
        usage.asOf = date_;
        for (const auto& counter : counters_) {
            // Never present a sum covering only a subset of the models.
            if (counter.seen != 0 && (!counter.perModel || counter.seen == models_)) {
                usage.metrics.push_back({counter.metric, counter.total});
            } else if (counter.seen != 0 || counter.metric == Metric::input || counter.metric == Metric::output) {
                usage.status = Status::partial;
            }
        }
        if (usage.metrics.empty()) usage.status = Status::empty;
        return usage;
    }

    bool null() override { return other(); }
    bool boolean(bool) override { return other(); }
    bool number_integer(number_integer_t) override { return other(); }
    bool number_float(number_float_t, const string_t&) override { return other(); }
    bool binary(binary_t&) override { return false; }

    bool number_unsigned(number_unsigned_t value) override {
        if (!target_) return other();
        if (value > std::numeric_limits<std::uint64_t>::max() - target_->total) return false;
        target_->total += value;
        ++target_->seen;
        target_ = nullptr;
        return withinLimits();
    }

    bool string(string_t& value) override {
        if (depth_ == 1 && name_ == "lastComputedDate") date_ = calendarDate(value);
        return other();
    }

    bool key(string_t& value) override {
        if (!names_[depth_].insert(value).second) return false;
        const bool inModel = inModels_ && depth_ == modelDepth;
        if (depth_ == 1 || inModel) {
            const auto known = std::ranges::find_if(counters_, [&](const Counter& counter) {
                return counter.key == value && counter.perModel == inModel;
            });
            target_ = known == counters_.end() ? nullptr : &*known;
        }
        if (depth_ == 1) name_ = std::move(value);
        return withinLimits();
    }

    bool start_object(std::size_t) override {
        if (target_ || !withinLimits()) return false;
        if (depth_ == 1 && name_ == "modelUsage") {
            inModels_ = foundModels_ = true;
        } else if (inModels_ && depth_ == modelDepth - 1) {
            ++models_;
        }
        names_[++depth_].clear();
        return true;
    }

    bool start_array(std::size_t) override {
        // The root and each model must be objects.
        if (depth_ == 0 || !other()) return false;
        ++depth_;
        return true;
    }

    bool end_object() override {
        if (--depth_ == 1) inModels_ = false;
        return withinLimits();
    }

    bool end_array() override {
        --depth_;
        return withinLimits();
    }

    // Parser diagnostics can contain fragments of the input, so they are dropped.
    bool parse_error(std::size_t, const std::string&, const Json::exception&) override { return false; }

private:
    static constexpr std::size_t modelDepth = 3;

    // A value that no counter expects. Models themselves must be objects.
    bool other() { return !target_ && !(inModels_ && depth_ == modelDepth - 1) && withinLimits(); }
    // Counts one parser event at the current depth.
    bool withinLimits() { return ++events_ <= maxEvents && depth_ <= maxDepth; }

    std::array<Counter, 7> counters_{{
        {"inputTokens", Metric::input, true},
        {"outputTokens", Metric::output, true},
        {"cacheReadInputTokens", Metric::cacheRead, true},
        {"cacheCreationInputTokens", Metric::cacheWrite, true},
        {"webSearchRequests", Metric::searches, true},
        {"totalSessions", Metric::sessions, false},
        {"totalMessages", Metric::messages, false},
    }};
    // A container at the last allowed depth opens one more level, where every event is rejected.
    std::array<std::set<std::string>, maxDepth + 2> names_;
    std::string name_;
    std::string date_;
    Counter* target_ = nullptr;
    std::size_t depth_ = 0;
    std::size_t events_ = 0;
    std::size_t models_ = 0;
    bool inModels_ = false;
    bool foundModels_ = false;
};
} // namespace

std::optional<SourceState> cacheState(const std::filesystem::path& file) {
    return fileState(file).transform([](const FileState& state) { return SourceState{{state}, {}}; });
}

Usage readClaude(const std::filesystem::path& file, const StopToken& stop) {
    if (const auto status = sourceStatus(file); status != Status::ready) return Usage{status};
    const auto contents = readCacheFile(file);
    if (!contents) return Usage{contents.error()};
    if (stop.stop_requested()) return Usage{Status::inaccessible};
    // The parser would treat a zero byte as the end of the input.
    if (contents->contains('\0')) return Usage{Status::incompatible};
    CacheTotals totals;
    return Json::sax_parse(*contents, &totals) ? totals.result() : Usage{Status::incompatible};
}

} // namespace aum
