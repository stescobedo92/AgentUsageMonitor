#pragma once

#include "collectors/detection.h"

namespace aum {

struct Reading {
    Agent agent;
    Usage usage;
    // True when the source did not change, so it was not parsed again.
    bool reused = false;
};

// Reads the counters of every agent on this device. Parses a source only when it may have
// changed. Use from one thread.
class Collector {
public:
    explicit Collector(Locations locations) : locations_(std::move(locations)) {}

    // Reads and searches everything again when `everything` is set. A stop returns the agents
    // read so far. Throws only std::bad_alloc and then stays usable.
    [[nodiscard]] std::vector<Reading> read(bool everything, const StopToken& stop = {});

    [[nodiscard]] std::vector<std::filesystem::path> files() const { return sourceFiles(locations_); }

private:
    struct Memory {
        SourceState state;
        std::optional<Usage> usage;
    };
    Locations locations_;
    CommandSearch commands_;
    std::array<Memory, agentCatalog.size()> memory_;
};

} // namespace aum
