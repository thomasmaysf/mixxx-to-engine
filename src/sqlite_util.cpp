#include "sqlite_util.hpp"

#include <utility>

namespace mte {

SqliteDb::SqliteDb(SqliteDb&& other) noexcept : db_(other.db_) {
    other.db_ = nullptr;
}

SqliteDb& SqliteDb::operator=(SqliteDb&& other) noexcept {
    if (this != &other) {
        close();
        db_ = other.db_;
        other.db_ = nullptr;
    }
    return *this;
}

SqliteDb::~SqliteDb() {
    close();
}

void SqliteDb::close() {
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

SqliteDb SqliteDb::open_readonly(const std::filesystem::path& path) {
    SqliteDb db;
    const auto uri = "file:" + path.string() + "?mode=ro";
    const int flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_URI | SQLITE_OPEN_FULLMUTEX;
    if (sqlite3_open_v2(uri.c_str(), &db.db_, flags, nullptr) != SQLITE_OK) {
        const std::string err = db.db_ ? sqlite3_errmsg(db.db_) : "unknown error";
        db.close();
        throw SqliteError("failed to open Mixxx DB read-only: " + err);
    }
    sqlite3_busy_timeout(db.db_, 5000);
    db.exec("PRAGMA query_only = ON;");
    db.exec("PRAGMA foreign_keys = ON;");
    return db;
}

SqliteDb SqliteDb::open_readwrite(const std::filesystem::path& path) {
    SqliteDb db;
    if (sqlite3_open_v2(path.c_str(), &db.db_,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        const std::string err = db.db_ ? sqlite3_errmsg(db.db_) : "unknown error";
        db.close();
        throw SqliteError("failed to open SQLite DB: " + err);
    }
    sqlite3_busy_timeout(db.db_, 5000);
    db.exec("PRAGMA foreign_keys = ON;");
    return db;
}

SqliteDb SqliteDb::snapshot_readonly(const std::filesystem::path& source,
                                     const std::filesystem::path& snapshot_path) {
    auto src = open_readonly(source);
    SqliteDb dst;
    if (sqlite3_open_v2(snapshot_path.c_str(), &dst.db_,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        nullptr) != SQLITE_OK) {
        const std::string err = dst.db_ ? sqlite3_errmsg(dst.db_) : "unknown error";
        dst.close();
        throw SqliteError("failed to create Mixxx snapshot: " + err);
    }
    sqlite3_backup* backup = sqlite3_backup_init(dst.db_, "main", src.handle(), "main");
    if (backup == nullptr) {
        throw SqliteError(std::string("sqlite3_backup_init failed: ") + sqlite3_errmsg(dst.db_));
    }
    const int rc = sqlite3_backup_step(backup, -1);
    sqlite3_backup_finish(backup);
    if (rc != SQLITE_DONE) {
        throw SqliteError(std::string("sqlite3_backup_step failed: ") + sqlite3_errmsg(dst.db_));
    }
    dst.exec("PRAGMA query_only = ON;");
    return dst;
}

void SqliteDb::exec(const std::string& sql) {
    char* err = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        std::string message = err ? err : "sqlite exec failed";
        sqlite3_free(err);
        throw SqliteError(message);
    }
}

std::string SqliteDb::query_text(const std::string& sql) {
    SqliteStmt stmt(*this, sql);
    if (!stmt.step()) {
        return {};
    }
    return stmt.column_text(0);
}

int64_t SqliteDb::query_int(const std::string& sql) {
    SqliteStmt stmt(*this, sql);
    if (!stmt.step()) {
        return 0;
    }
    return stmt.column_int(0);
}

SqliteStmt::SqliteStmt(SqliteDb& db, const std::string& sql) : db_(db.handle()) {
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt_, nullptr) != SQLITE_OK) {
        throw SqliteError(std::string("prepare failed: ") + sqlite3_errmsg(db_) + " SQL: " + sql);
    }
}

SqliteStmt::~SqliteStmt() {
    if (stmt_ != nullptr) {
        sqlite3_finalize(stmt_);
    }
}

void SqliteStmt::bind_int(int index, int64_t value) {
    if (sqlite3_bind_int64(stmt_, index, value) != SQLITE_OK) {
        throw SqliteError(std::string("bind_int failed: ") + sqlite3_errmsg(db_));
    }
}

void SqliteStmt::bind_text(int index, const std::string& value) {
    if (sqlite3_bind_text(stmt_, index, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK) {
        throw SqliteError(std::string("bind_text failed: ") + sqlite3_errmsg(db_));
    }
}

bool SqliteStmt::step() {
    const int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) {
        return true;
    }
    if (rc == SQLITE_DONE) {
        return false;
    }
    throw SqliteError(std::string("step failed: ") + sqlite3_errmsg(db_));
}

void SqliteStmt::reset() {
    sqlite3_reset(stmt_);
    sqlite3_clear_bindings(stmt_);
}

int64_t SqliteStmt::column_int(int index) const {
    return sqlite3_column_int64(stmt_, index);
}

double SqliteStmt::column_double(int index) const {
    return sqlite3_column_double(stmt_, index);
}

std::string SqliteStmt::column_text(int index) const {
    const unsigned char* text = sqlite3_column_text(stmt_, index);
    if (text == nullptr) {
        return {};
    }
    return reinterpret_cast<const char*>(text);
}

std::vector<uint8_t> SqliteStmt::column_blob(int index) const {
    const void* data = sqlite3_column_blob(stmt_, index);
    const int size = sqlite3_column_bytes(stmt_, index);
    if (data == nullptr || size <= 0) {
        return {};
    }
    const auto* bytes = static_cast<const uint8_t*>(data);
    return std::vector<uint8_t>(bytes, bytes + size);
}

bool SqliteStmt::column_is_null(int index) const {
    return sqlite3_column_type(stmt_, index) == SQLITE_NULL;
}

}  // namespace mte
