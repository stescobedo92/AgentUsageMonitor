#include "collectors/collector.h"
#include "collectors/readers.h"

#include <algorithm>
#include <utility>

namespace aum {
namespace {
// Only results that follow from the content stay valid while the content is the same. A
// locked file can become readable without any change.
bool dependsOnContent(Status status) {
    return status == Status::ready || status == Status::partial || status == Status::empty ||
           status == Status::incompatible;
}
} // namespace

std::vector<Reading> Collector::read(bool everything, const StopToken& stop) {
    if (everything) {
        commands_ = {};
        memory_ = {};
    }
    std::vector<Reading> readings;
    readings.reserve(agentCatalog.size());
    for (auto& agent : detectAgents(locations_, commands_, stop)) {
        if (stop.stop_requested()) break;
        auto& memory = memory_[std::to_underlying(agent.id)];
        // The path is checked every time. Only the parsing is skipped.
        const bool safe = agent.state && sourceStatus(agent.file) == Status::ready;
        // Taken before the read, so a change during the read is noticed the next time.
        const auto state = safe ? agent.state(agent.file) : std::nullopt;
        if (state && memory.usage && memory.state == *state) {
            readings.push_back({std::move(agent), *memory.usage, true});
            continue;
        }
        const bool reliable = state && std::ranges::all_of(state->files, settled);
        memory.usage.reset();
        auto usage = readUsage(agent, stop);
        if (reliable && dependsOnContent(usage.status)) memory = {*state, usage};
        readings.push_back({std::move(agent), std::move(usage)});
    }
    return readings;
}

} // namespace aum
