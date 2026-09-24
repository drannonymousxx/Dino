// SqliteDb.hpp — internal RAII SQLite connection helper.
// Not part of the public API. Included only by SqliteStore.cpp.
#pragma once

#include "relayx/storage/IPacketStore.hpp" // StoreErrorCode, Result
#include "relayx/common/Result.hpp"

#include <sqlite3.h>
#include <string>

namespace relayx {

// Lightweight RAII wrapper around sqlite3*.
// Handles open/close lifecycle and one-time schema setup.
// Provides release() to transfer ownership to SqliteStore.
struct SqliteDb {
    sqlite3* db = nullptr;

    SqliteDb() = default;
    ~SqliteDb() { if (db) { sqlite3_close(db); db = nullptr; } }

    SqliteDb(const SqliteDb&) = delete;
    SqliteDb& operator=(const SqliteDb&) = delete;
    SqliteDb(SqliteDb&& o) noexcept : db(o.db) { o.db = nullptr; }

    // Transfer raw pointer to caller; destructor becomes a no-op.
    sqlite3* release() noexcept { sqlite3* p = db; db = nullptr; return p; }

    // Open/create database, apply pragmas, and create schema.
    static Result<SqliteDb, StoreErrorCode> open(const std::string& path);

private:
    Result<void, StoreErrorCode> configure();
    Result<void, StoreErrorCode> init_schema();
};

} // namespace relayx
