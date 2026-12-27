#pragma once

#include "collectors/detection.h"

namespace aum {

// Readers treat the file as hostile and report every failure as a Status. They throw only
// std::bad_alloc and then leave nothing open. Calls are independent and thread-safe. Each
// may block on local storage. A stop request ends a read early with an inaccessible source.
// A read that was about to finish may still return its complete result.
[[nodiscard]] Usage readUsage(const Agent& agent, const StopToken& stop = {});

// O(rows) in one read transaction, limited to 3 seconds.
[[nodiscard]] Usage readCodex(const std::filesystem::path& file, const StopToken& stop = {});
[[nodiscard]] Usage readOpenCode(const std::filesystem::path& file, const StopToken& stop = {});

// O(n log n) in the file size. Limited to 4 MiB, 32 levels and 100,000 parser events.
[[nodiscard]] Usage readClaude(const std::filesystem::path& file, const StopToken& stop = {});

// Equal states mean equal counters, except for changes that are not settled yet. Never
// parses the source. Nothing when the system refuses. O(1). Thread-safe.
[[nodiscard]] std::optional<SourceState> databaseState(const std::filesystem::path& file);
[[nodiscard]] std::optional<SourceState> cacheState(const std::filesystem::path& file);

} // namespace aum
