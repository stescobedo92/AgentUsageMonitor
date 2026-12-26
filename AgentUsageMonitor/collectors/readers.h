#pragma once

#include "collectors/detection.h"

namespace aum {

// Readers treat the file as hostile and report every failure as a Status. They throw only
// std::bad_alloc. Calls are independent and thread-safe. Each may block on local storage.
Usage readUsage(const Agent& agent);

// O(rows) in one read transaction, limited to 3 seconds.
Usage readCodex(const std::filesystem::path& file);
Usage readOpenCode(const std::filesystem::path& file);

// Limited to 4 MiB, 32 levels and 100,000 parser events.
Usage readClaude(const std::filesystem::path& file);

} // namespace aum
