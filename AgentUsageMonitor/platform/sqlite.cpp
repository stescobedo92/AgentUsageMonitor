#include "platform/sqlite.h"

#include <array>
#include <string>
#include <utility>

namespace aum::sqlite {
namespace {

class Category final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override { return "SQLite"; }
    [[nodiscard]] std::string message(int code) const override { return sqlite3_errstr(code); }
    [[nodiscard]] std::error_condition default_error_condition(int code) const noexcept override {
        return {code & 0xff, *this};
    }
};

// The identifier and value of a limit or setting.
using Option = std::pair<int, int>;
constexpr std::array limits{
    Option{SQLITE_LIMIT_LENGTH, 8 * 1024 * 1024}, Option{SQLITE_LIMIT_SQL_LENGTH, 128 * 1024},
    Option{SQLITE_LIMIT_COLUMN, 256},             Option{SQLITE_LIMIT_EXPR_DEPTH, 64},
    Option{SQLITE_LIMIT_ATTACHED, 0},             Option{SQLITE_LIMIT_VDBE_OP, 25000},
};

constexpr std::array settings{
    Option{SQLITE_DBCONFIG_DEFENSIVE, 1},
    Option{SQLITE_DBCONFIG_ENABLE_TRIGGER, 0},
    Option{SQLITE_DBCONFIG_ENABLE_VIEW, 0},
    Option{SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0},
};

// Escapes everything except plain characters, so a file name cannot add parameters.
std::u8string stillUri(std::u8string_view path) {
    constexpr std::u8string_view plain =
        u8"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/";
    constexpr std::u8string_view digits = u8"0123456789abcdef";
    std::u8string uri = u8"file://";
    uri.reserve(uri.size() + path.size() * 3 + 16);
#ifdef _WIN32
    uri += u8'/';
#endif
    for (const auto character : path) {
#ifdef _WIN32
        // The colon can only belong to the drive.
        if (character == u8'\\' || character == u8':') {
            uri += character == u8':' ? u8':' : u8'/';
            continue;
        }
#endif
        if (plain.contains(character)) {
            uri += character;
        } else {
            uri += u8'%';
            uri += digits[character >> 4];
            uri += digits[character & 0xf];
        }
    }
    return uri += u8"?immutable=1";
}

} // namespace

const std::error_category& category() noexcept {
    static const Category instance;
    return instance;
}

std::expected<Database, std::error_code> openForeign(const std::filesystem::path& file, Access access) {
    std::u8string path;
    int flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW | SQLITE_OPEN_PRIVATECACHE;
    try {
        path = file.u8string();
        if (access == Access::still) {
            path = stillUri(path);
            flags |= SQLITE_OPEN_URI;
        }
    } catch (const std::system_error&) {
        // Windows allows names that are not valid UTF-16. SQLite cannot open them.
        return std::unexpected(error(SQLITE_CANTOPEN));
    }
    sqlite3* raw = nullptr;
    const int opened = sqlite3_open_v2(reinterpret_cast<const char*>(path.c_str()), &raw, flags, nullptr);
    // A failed open can still return a connection that must be closed.
    Database db(raw);
    if (opened != SQLITE_OK) return std::unexpected(error(opened));
    if (sqlite3_db_readonly(db.get(), "main") != 1) return std::unexpected(error(SQLITE_CANTOPEN));
    for (const auto& [id, enabled] : settings) {
        if (const int rc = sqlite3_db_config(db.get(), id, enabled, nullptr); rc != SQLITE_OK) {
            return std::unexpected(error(rc));
        }
    }
    for (const auto& [id, value] : limits) sqlite3_limit(db.get(), id, value);
    return db;
}

std::expected<Statement, std::error_code> prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    const int rc = sqlite3_prepare_v3(db, sql, -1, SQLITE_PREPARE_NO_VTAB, &raw, nullptr);
    Statement statement(raw);
    if (rc != SQLITE_OK) return std::unexpected(error(rc));
    return statement;
}

std::expected<bool, std::error_code> step(const Statement& statement) {
    switch (const int rc = sqlite3_step(statement.get())) {
    case SQLITE_ROW: return true;
    case SQLITE_DONE: return false;
    default: return std::unexpected(error(rc));
    }
}

} // namespace aum::sqlite
