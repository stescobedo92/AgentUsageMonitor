#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace aum {

enum class Metric {
    total, input, output, reasoning, cacheRead, cacheWrite, searches, sessions, messages
};

struct Measurement {
    Metric metric;
    std::uint64_t amount;
    bool operator==(const Measurement&) const = default;
};

enum class Status { ready, partial, missing, empty, incompatible, inaccessible, unsupported };

struct Usage {
    explicit Usage(Status initial) : status(initial) {}
    Status status;
    std::vector<Measurement> metrics;
    std::string asOf;
};

using Reader = Usage (*)(const std::filesystem::path&);

struct Agent {
    std::string_view name;
    bool executableFound;
    std::string_view source;
    std::filesystem::path file;
    Reader reader;
};

Usage readUsage(const Agent& agent);
Usage readCodex(const std::filesystem::path& file);
Usage readOpenCode(const std::filesystem::path& file);
Usage readClaude(const std::filesystem::path& file);

std::string_view description(Status status);
std::string_view label(Metric metric);
std::string_view unit(Metric metric, std::uint64_t amount);
std::string formatNumber(std::uint64_t amount);

} // namespace aum
