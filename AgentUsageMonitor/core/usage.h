#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace aum {

enum class Metric : std::uint8_t {
    total, input, output, reasoning, cacheRead, cacheWrite, searches, sessions, messages
};

struct Measurement {
    Metric metric;
    std::uint64_t amount;
    bool operator==(const Measurement&) const = default;
};

enum class Status : std::uint8_t { ready, partial, missing, empty, incompatible, inaccessible, unsupported };

// A metric that cannot be measured is absent. It is never reported as zero.
struct Usage {
    explicit Usage(Status initial) : status(initial) {}
    Status status;
    std::vector<Measurement> metrics;
    std::string asOf;
};

// Text for people. O(1), thread-safe and never throws.
[[nodiscard]] std::string_view description(Status status);
[[nodiscard]] std::string_view label(Metric metric);
[[nodiscard]] std::string_view unit(Metric metric, std::uint64_t amount);

// Groups digits with spaces. O(digits), thread-safe. Throws only std::bad_alloc.
[[nodiscard]] std::string formatNumber(std::uint64_t amount);

} // namespace aum
