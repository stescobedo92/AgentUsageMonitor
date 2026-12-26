#include "collectors/readers.h"
#include "platform/local_file.h"

#include <sqlite3.h>

#include <array>
#include <chrono>
#include <limits>
#include <memory>
#include <span>

namespace aum {
namespace {

using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
using Clock = std::chrono::steady_clock;

struct Column {
    std::string_view name;
    Metric metric;
};
constexpr Column codex[] = {{"tokens_used", Metric::total}};
constexpr Column openCode[] = {
    {"tokens_input", Metric::input},
    {"tokens_output", Metric::output},
    {"tokens_reasoning", Metric::reasoning},
    {"tokens_cache_read", Metric::cacheRead},
    {"tokens_cache_write", Metric::cacheWrite},
};

struct Query {
    std::string_view table;
    std::span<const Column> columns;
};

Status failure(int code) {
    switch (code & 0xff) {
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

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    sqlite3_prepare_v3(db, sql, -1, SQLITE_PREPARE_NO_VTAB, &raw, nullptr);
    return {raw, sqlite3_finalize};
}

// Reject views, virtual tables and generated token columns. A counter must be a
// stored value, never a computation supplied by a third-party database.
bool validTable(sqlite3* db, const Query& query) {
    // Direct PRAGMAs cannot be shadowed by objects named pragma_table_list
    // or pragma_table_xinfo in the database. Only fixed table names reach here.
    const std::string argument = "('" + std::string(query.table) + "')";
    auto tables = prepare(db, ("PRAGMA main.table_list" + argument).c_str());
    if (!tables || sqlite3_step(tables.get()) != SQLITE_ROW) return false;
    const auto* type = reinterpret_cast<const char*>(sqlite3_column_text(tables.get(), 2));
    if (!type || std::string_view(type) != "table" || sqlite3_step(tables.get()) != SQLITE_DONE) {
        return false;
    }
    auto info = prepare(db, ("PRAGMA main.table_xinfo" + argument).c_str());
    if (!info || sqlite3_column_count(info.get()) < 7) return false;
    std::size_t matches = 0;
    int rc;
    while ((rc = sqlite3_step(info.get())) == SQLITE_ROW) {
        if (sqlite3_column_int(info.get(), 6) != 0) continue;
        const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(info.get(), 1));
        for (const auto& column : query.columns) {
            if (name && column.name == name) {
                ++matches;
            }
        }
    }
    return rc == SQLITE_DONE && matches == query.columns.size();
}

int allowCounters(void* context, int operation, const char* table, const char* column,
                  const char* database, const char* origin) {
    if (operation == SQLITE_SELECT && !origin) {
        return SQLITE_OK;
    }
    const auto& query = *static_cast<const Query*>(context);
    if (operation == SQLITE_READ && !origin && database && std::string_view(database) == "main" &&
        table && query.table == table && column) {
        for (const auto& counter : query.columns) {
            if (counter.name == column) {
                return SQLITE_OK;
            }
        }
    }
    return SQLITE_DENY;
}

Usage sumCounters(sqlite3* db, Query& query) {
    if (!validTable(db, query)) {
        return Usage{failure(sqlite3_errcode(db) == SQLITE_OK ? SQLITE_ERROR : sqlite3_errcode(db))};
    }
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
    auto statement = prepare(db, sql.c_str());
    if (!statement) {
        return Usage{failure(sqlite3_errcode(db))};
    }

    Usage result{Status::ready};
    std::vector<std::uint64_t> totals(query.columns.size());
    int rc;
    while ((rc = sqlite3_step(statement.get())) == SQLITE_ROW) {
        bool measured = false;
        for (std::size_t i = 0; i < totals.size(); ++i) {
            const int index = static_cast<int>(i);
            const int type = sqlite3_column_type(statement.get(), index);
            if (type == SQLITE_NULL) {
                result.status = Status::partial;
                continue;
            }
            if (type != SQLITE_INTEGER) {
                return Usage{Status::incompatible};
            }
            const auto value = sqlite3_column_int64(statement.get(), index);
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
    if (rc != SQLITE_DONE) {
        return Usage{failure(rc)};
    }
    // Both schemas use zero as a default, even when no usage was collected.
    for (std::size_t i = 0; i < totals.size(); ++i) {
        if (totals[i] > 0) {
            result.metrics.push_back({query.columns[i].metric, totals[i]});
        }
    }
    if (result.metrics.empty()) {
        result.status = Status::empty;
    }
    return result;
}

Usage readDatabase(const std::filesystem::path& file, Query query) {
    if (const auto status = sourceStatus(file); status != Status::ready) return Usage{status};
    for (const char* suffix : {"-wal", "-shm", "-journal"}) {
        auto sidecar = file;
        sidecar += suffix;
        if (sourceStatus(sidecar) == Status::inaccessible) return Usage{Status::inaccessible};
    }
    const auto path = file.u8string();
    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(reinterpret_cast<const char*>(path.c_str()), &raw,
        SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW | SQLITE_OPEN_PRIVATECACHE, nullptr);
    Database db(raw, sqlite3_close);
    if (rc != SQLITE_OK || sqlite3_db_readonly(db.get(), "main") != 1 ||
        sqlite3_db_config(db.get(), SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr) != SQLITE_OK ||
        sqlite3_db_config(db.get(), SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr) != SQLITE_OK ||
        sqlite3_db_config(db.get(), SQLITE_DBCONFIG_ENABLE_VIEW, 0, nullptr) != SQLITE_OK ||
        sqlite3_db_config(db.get(), SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr) != SQLITE_OK) {
        return Usage{Status::inaccessible};
    }
    sqlite3_limit(db.get(), SQLITE_LIMIT_LENGTH, 8 * 1024 * 1024);
    sqlite3_limit(db.get(), SQLITE_LIMIT_SQL_LENGTH, 128 * 1024);
    sqlite3_limit(db.get(), SQLITE_LIMIT_COLUMN, 256);
    sqlite3_limit(db.get(), SQLITE_LIMIT_EXPR_DEPTH, 64);
    sqlite3_limit(db.get(), SQLITE_LIMIT_ATTACHED, 0);
    sqlite3_limit(db.get(), SQLITE_LIMIT_VDBE_OP, 25000);
    sqlite3_busy_timeout(db.get(), 150);
    auto deadline = Clock::now() + std::chrono::seconds(3);
    sqlite3_progress_handler(db.get(), 1000, [](void* data) -> int {
        return Clock::now() >= *static_cast<Clock::time_point*>(data);
    }, &deadline);

    // Keep schema validation and aggregation on a single read snapshot.
    // Closing this read-only connection releases the transaction.
    const int begin = sqlite3_exec(db.get(), "BEGIN", nullptr, nullptr, nullptr);
    if (begin != SQLITE_OK) return Usage{failure(begin)};

    // A migration can leave both tables populated with the same sessions.
    // Select the newer format when present and never combine the two.
    if (query.table == "session") {
        auto check = prepare(db.get(), "SELECT 1 FROM main.sqlite_schema WHERE name='session_v2' LIMIT 1");
        if (!check) {
            return Usage{failure(sqlite3_errcode(db.get()))};
        }
        const int state = sqlite3_step(check.get());
        if (state == SQLITE_ROW) {
            query.table = "session_v2";
        } else if (state != SQLITE_DONE) {
            return Usage{failure(state)};
        }
    }
    return sumCounters(db.get(), query);
}

} // namespace

Usage readCodex(const std::filesystem::path& file) {
    return readDatabase(file, {"threads", codex});
}

Usage readOpenCode(const std::filesystem::path& file) {
    return readDatabase(file, {"session", openCode});
}

} // namespace aum
