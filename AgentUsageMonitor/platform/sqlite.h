#pragma once

#include "platform/resource.h"

#include <sqlite3.h>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <system_error>

namespace aum::sqlite {

// SQLite result codes. Extended codes compare equal to the general condition they refine.
[[nodiscard]] const std::error_category& category() noexcept;
[[nodiscard]] inline std::error_code error(int code) noexcept { return {code, category()}; }

// The _v2 form also releases a connection whose statements still exist.
using Database = Unique<Closing<sqlite3*, sqlite3_close_v2>>;
using Statement = Unique<Closing<sqlite3_stmt*, sqlite3_finalize>>;

// Results are ordinary outcomes, so they are returned. Nothing here throws except
// std::bad_alloc. Use a connection from one thread at a time.

enum class Access : std::uint8_t {
    shared, // Uses the locks of SQLite. In log mode it can create the -wal and -shm files.
    still,  // No locks and no other files. The caller must check that nothing was written.
};

// Opens a database that another program owns. It cannot change data, load code, follow a
// link, run triggers or attach files, and refuses oversized values and statements.
[[nodiscard]] std::expected<Database, std::error_code> openForeign(const std::filesystem::path& file,
                                                                   Access access = Access::shared);

[[nodiscard]] std::expected<Statement, std::error_code> prepare(sqlite3* db, const char* sql);

// True when a row is available and false after the last one.
[[nodiscard]] std::expected<bool, std::error_code> step(const Statement& statement);

} // namespace aum::sqlite
