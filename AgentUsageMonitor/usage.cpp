#include "usage.h"

namespace aum {

Usage readUsage(const Agent& agent) {
    if (!agent.reader) {
        return Usage{Status::unsupported};
    }
    if (agent.file.empty()) {
        return Usage{Status::missing};
    }
    return agent.reader(agent.file);
}

std::string_view description(Status status) {
    switch (status) {
    case Status::ready: return "Local data";
    case Status::partial: return "Partial · some counters are missing";
    case Status::missing: return "Usage file not found";
    case Status::empty: return "No verifiable measurements";
    case Status::incompatible: return "Invalid data or unsupported format";
    case Status::inaccessible: return "Source is locked, unsafe or inaccessible";
    case Status::unsupported: return "No compatible local source";
    }
    return "Unavailable";
}

std::string_view label(Metric metric) {
    switch (metric) {
    case Metric::total: return "Thread total";
    case Metric::input: return "Input";
    case Metric::output: return "Output";
    case Metric::reasoning: return "Reasoning";
    case Metric::cacheRead: return "Cache read";
    case Metric::cacheWrite: return "Cache write";
    case Metric::searches: return "Web search";
    case Metric::sessions: return "Sessions";
    case Metric::messages: return "Messages";
    }
    return {};
}

std::string_view unit(Metric metric, std::uint64_t amount) {
    switch (metric) {
    case Metric::searches: return amount == 1 ? "request" : "requests";
    case Metric::sessions: return amount == 1 ? "session" : "sessions";
    case Metric::messages: return amount == 1 ? "message" : "messages";
    default: return amount == 1 ? "token" : "tokens";
    }
}

std::string formatNumber(std::uint64_t amount) {
    std::string number = std::to_string(amount);
    for (auto position = number.size(); position > 3; position -= 3) {
        number.insert(position - 3, " ");
    }
    return number;
}

} // namespace aum
