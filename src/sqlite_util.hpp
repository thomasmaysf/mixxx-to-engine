#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace mte {

class SqliteError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class SqliteDb {
public:
    SqliteDb() = default;
    SqliteDb(const SqliteDb&) = delete;
    SqliteDb& operator=(const SqliteDb&) = delete;
    SqliteDb(SqliteDb&& other) noexcept;
    SqliteDb& operator=(SqliteDb&& other) noexcept;
    ~SqliteDb();

    static SqliteDb open_readonly(const std::filesystem::path& path);
    static SqliteDb open_readwrite(const std::filesystem::path& path);
    static SqliteDb snapshot_readonly(const std::filesystem::path& source,
                                      const std::filesystem::path& snapshot_path);

    sqlite3* handle() const { return db_; }
    void exec(const std::string& sql);
    std::string query_text(const std::string& sql);
    int64_t query_int(const std::string& sql);
    void close();

private:
    sqlite3* db_ = nullptr;
};

class SqliteStmt {
public:
    SqliteStmt(SqliteDb& db, const std::string& sql);
    SqliteStmt(const SqliteStmt&) = delete;
    SqliteStmt& operator=(const SqliteStmt&) = delete;
    ~SqliteStmt();

    void bind_int(int index, int64_t value);
    void bind_text(int index, const std::string& value);
    bool step();
    void reset();

    int64_t column_int(int index) const;
    double column_double(int index) const;
    std::string column_text(int index) const;
    std::vector<uint8_t> column_blob(int index) const;
    bool column_is_null(int index) const;

private:
    sqlite3* db_ = nullptr;
    sqlite3_stmt* stmt_ = nullptr;
};

}  // namespace mte
