#include "collectors/readers.h"
#include "platform/local_file.h"
#include "platform/sqlite.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <span>
#include <thread>
#include <tuple>

namespace aum {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Failure = std::unexpected<std::error_code>;

struct Column {
    std::string_view name;
    Metric metric;
};
constexpr std::array codex{Column{"tokens_used", Metric::total}};
constexpr std::array openCode{
    Column{"tokens_input", Metric::input},          Column{"tokens_output", Metric::output},
    Column{"tokens_reasoning", Metric::reasoning},  Column{"tokens_cache_read", Metric::cacheRead},
    Column{"tokens_cache_write", Metric::cacheWrite},
};

struct Query {
    std::string_view table;
    std::span<const Column> columns;
};

// Positions in the documented file formats of SQLite.
constexpr std::uint64_t headerStart = 16;
constexpr auto headerBytes = 16uz;  // Contains the log mode and the change counter
constexpr auto indexBytes = 48uz;   // Contains the transaction counter of log mode
constexpr auto writeVersion = 18 - headerStart;
constexpr std::byte logMode{2};

fs::path sidecar(const fs::path& file, const char* suffix) {
    auto path = file;
    path += suffix;
    return path;
}

struct Deadline {
    Clock::time_point at;
    StopToken stop;
};

Status statusOf(const std::error_code& error) {
    switch (error.default_error_condition().value()) {
    case SQLITE_ERROR:
    case SQLITE_AUTH:
    case SQLITE_CORRUPT:
    case SQLITE_NOTADB:
    case SQLITE_MISMATCH:
        return Status::incompatible;
    default:
        return Status::inaccessible;
    }
}

// Empty for NULL. The text is valid until the statement moves on.
std::string_view text(const sqlite::Statement& statement, int column) {
    const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), column));
    return value ? std::string_view(value) : std::string_view{};
}

// Reject views, virtual tables and generated token columns. A counter must be a
// stored value, never a computation supplied by a third-party database.
std::expected<void, std::error_code> checkTable(sqlite3* db, const Query& query) {
    // Direct PRAGMAs cannot be shadowed by objects named pragma_table_list
    // or pragma_table_xinfo in the database. Only fixed table names reach here.
    const Failure mismatch(sqlite::error(SQLITE_MISMATCH));
    const std::string argument = "('" + std::string(query.table) + "')";
    const auto tables = sqlite::prepare(db, ("PRAGMA main.table_list" + argument).c_str());
    if (!tables) return Failure(tables.error());
    const auto table = sqlite::step(*tables);
    if (!table) return Failure(table.error());
    if (!*table || text(*tables, 2) != "table") return mismatch;
    const auto second = sqlite::step(*tables);
    if (!second) return Failure(second.error());
    if (*second) return mismatch;

    const auto info = sqlite::prepare(db, ("PRAGMA main.table_xinfo" + argument).c_str());
    if (!info) return Failure(info.error());
    if (sqlite3_column_count(info->get()) < 7) return mismatch;
    std::ptrdiff_t matches = 0;
    while (true) {
        const auto row = sqlite::step(*info);
        if (!row) return Failure(row.error());
        if (!*row) break;
        if (sqlite3_column_int(info->get(), 6) != 0) continue;
        matches += std::ranges::count(query.columns, text(*info, 1), &Column::name);
    }
    if (matches != std::ssize(query.columns)) return mismatch;
    return {};
}

int allowCounters(void* context, int operation, const char* table, const char* column,
                  const char* database, const char* origin) {
    if (operation == SQLITE_SELECT && !origin) {
        return SQLITE_OK;
    }
    const auto& query = *static_cast<const Query*>(context);
    if (operation == SQLITE_READ && !origin && database && std::string_view(database) == "main" &&
        table && query.table == table && column &&
        std::ranges::find(query.columns, std::string_view(column), &Column::name) != query.columns.end()) {
        return SQLITE_OK;
    }
    return SQLITE_DENY;
}

Usage sumCounters(sqlite3* db, Query& query) {
    if (const auto valid = checkTable(db, query); !valid) return Usage{statusOf(valid.error())};
    if (sqlite3_set_authorizer(db, allowCounters, &query) != SQLITE_OK) {
        return Usage{Status::inaccessible};
    }

    // Names come solely from the fixed descriptors above.
    std::string sql = "SELECT ";
    for (const auto& column : query.columns) {
        sql += column.name;
        sql += ',';
    }
    sql.pop_back();
    sql += " FROM main.";
    sql += query.table;
    sql += " NOT INDEXED";
    const auto statement = sqlite::prepare(db, sql.c_str());
    if (!statement) return Usage{statusOf(statement.error())};

    Usage result{Status::ready};
    std::vector<std::uint64_t> totals(query.columns.size());
    while (true) {
        const auto row = sqlite::step(*statement);
        if (!row) return Usage{statusOf(row.error())};
        if (!*row) break;
        bool measured = false;
        for (auto i = 0uz; i < totals.size(); ++i) {
            const int index = static_cast<int>(i);
            const int type = sqlite3_column_type(statement->get(), index);
            if (type == SQLITE_NULL) {
                result.status = Status::partial;
                continue;
            }
            if (type != SQLITE_INTEGER) {
                return Usage{Status::incompatible};
            }
            const auto value = sqlite3_column_int64(statement->get(), index);
            if (value < 0 || static_cast<std::uint64_t>(value) > std::numeric_limits<std::uint64_t>::max() - totals[i]) {
                return Usage{Status::incompatible};
            }
            totals[i] += static_cast<std::uint64_t>(value);
            measured |= value > 0;
        }
        if (!measured) {
            result.status = Status::partial;
        }
    }
    // Both schemas use zero as a default, even when no usage was collected.
    for (auto i = 0uz; i < totals.size(); ++i) {
        if (totals[i] > 0) {
            result.metrics.push_back({query.columns[i].metric, totals[i]});
        }
    }
    if (result.metrics.empty()) {
        result.status = Status::empty;
    }
    return result;
}

Usage readSnapshot(const fs::path& file, Query query, const Deadline& deadline, sqlite::Access access) {
    const auto db = sqlite::openForeign(file, access);
    if (!db) return Usage{Status::inaccessible};
    sqlite3_busy_timeout(db->get(), 150);
    sqlite3_progress_handler(db->get(), 1000, [](void* data) -> int {
        const auto& limit = *static_cast<const Deadline*>(data);
        return limit.stop.stop_requested() || Clock::now() >= limit.at;
    }, const_cast<Deadline*>(&deadline)); // NOLINT(cppcoreguidelines-pro-type-const-cast)

    // Keep schema validation and aggregation on a single read snapshot.
    // Closing this read-only connection releases the transaction.
    if (const int rc = sqlite3_exec(db->get(), "BEGIN", nullptr, nullptr, nullptr); rc != SQLITE_OK) {
        return Usage{statusOf(sqlite::error(rc))};
    }

    // A migration can leave both tables populated with the same sessions.
    // Select the newer format when present and never combine the two.
    if (query.table == "session") {
        const auto check = sqlite::prepare(db->get(), "SELECT 1 FROM main.sqlite_schema WHERE name='session_v2' LIMIT 1");
        if (!check) return Usage{statusOf(check.error())};
        const auto newer = sqlite::step(*check);
        if (!newer) return Usage{statusOf(newer.error())};
        if (*newer) query.table = "session_v2";
    }
    return sumCounters(db->get(), query);
}

// In log mode with nothing in the log, everything is in the main file. A normal connection
// would still create the log and its index in the folder of the agent.
bool isStill(const SourceState& state) {
    const auto& [main, log, journal] = state.files;
    return main != FileState{} && state.counters[writeVersion] == logMode && log.size == 0 && journal == FileState{};
}

// The state of a database that can be read without locks. Waits about 2 seconds after a change,
// because a change that follows within the precision of file times could go unnoticed.
std::optional<SourceState> stillState(const fs::path& file, const StopToken& stop) {
    const auto state = databaseState(file);
    if (!state || !isStill(*state)) return std::nullopt;
    for (int attempt = 0; attempt < 50 && !stop.stop_requested(); ++attempt) {
        if (std::ranges::all_of(state->files, settled)) return state;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        // Another change means that a program is at work, so waiting is pointless.
        if (databaseState(file) != state) break;
    }
    return std::nullopt;
}

Usage readDatabase(const fs::path& file, const Query& query, const StopToken& stop) {
    if (const auto status = sourceStatus(file); status != Status::ready) return Usage{status};
    for (const char* suffix : {"-wal", "-shm", "-journal"}) {
        if (sourceStatus(sidecar(file, suffix)) == Status::inaccessible) return Usage{Status::inaccessible};
    }
    const auto before = stillState(file, stop);
    if (stop.stop_requested()) return Usage{Status::inaccessible};
    const Deadline deadline{Clock::now() + std::chrono::seconds(3), stop};
    if (before) {
        auto usage = readSnapshot(file, query, deadline, sqlite::Access::still);
        // Without locks, the result is only valid if no program wrote in the meantime.
        if (databaseState(file) == before) return usage;
    }
    return readSnapshot(file, query, deadline, sqlite::Access::shared);
}

} // namespace

std::optional<SourceState> databaseState(const fs::path& file) {
    SourceState state;
    const std::array paths{file, sidecar(file, "-wal"), sidecar(file, "-journal")};
    for (auto i = 0uz; i < paths.size(); ++i) {
        const auto entry = fileState(paths[i]);
        if (!entry) return std::nullopt;
        state.files[i] = *entry;
    }
    const std::span counters(state.counters);
    static_assert(headerBytes + indexBytes == std::tuple_size_v<decltype(state.counters)>);
    if (state.files[0].size && readPart(file, headerStart, counters.first(headerBytes)) != headerBytes) {
        return std::nullopt;
    }
    // A commit can reuse space in the log without changing its size. The index counts them all.
    if (state.files[1].size) {
        static_cast<void>(readPart(sidecar(file, "-shm"), 0, counters.last(indexBytes)));
    }
    return state;
}

Usage readCodex(const std::filesystem::path& file, const StopToken& stop) {
    return readDatabase(file, {"threads", codex}, stop);
}

Usage readOpenCode(const std::filesystem::path& file, const StopToken& stop) {
    return readDatabase(file, {"session", openCode}, stop);
}

} // namespace aum
