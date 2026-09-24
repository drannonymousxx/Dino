// SqliteDb.cpp — RAII SQLite connection: open, configure pragmas, schema init, migration.
// STORE-010,014,015

#include "SqliteDb.hpp"

#include <string>

namespace relayx {

// ---------------------------------------------------------------------------
// Schema DDL — executed once per database file (CREATE IF NOT EXISTS).
// All DDL runs inside a single transaction so crash leaves an empty, valid DB.
// Schema version 1.
// ---------------------------------------------------------------------------
static const char* SCHEMA_DDL =
    "PRAGMA user_version=1;"
    "BEGIN;"
    "CREATE TABLE IF NOT EXISTS packets("
    "  message_id    TEXT    NOT NULL PRIMARY KEY,"
    "  packet_type   INTEGER NOT NULL,"
    "  priority      INTEGER NOT NULL,"
    "  origin_device TEXT    NOT NULL,"
    "  protocol_ver  INTEGER NOT NULL,"
    "  created_at    INTEGER NOT NULL,"
    "  expires_at    INTEGER NOT NULL,"
    "  state         INTEGER NOT NULL DEFAULT 0,"
    "  blob          BLOB    NOT NULL,"
    "  received_at   INTEGER NOT NULL"
    ");"
    "CREATE INDEX IF NOT EXISTS idx_pkt_state   ON packets(state);"
    "CREATE INDEX IF NOT EXISTS idx_pkt_expires ON packets(expires_at);"
    "CREATE TABLE IF NOT EXISTS replay_hashes("
    "  replay_hash TEXT    NOT NULL PRIMARY KEY,"
    "  expires_at  INTEGER NOT NULL"
    ");"
    "CREATE INDEX IF NOT EXISTS idx_rpl_expires ON replay_hashes(expires_at);"
    "COMMIT;";

// ---------------------------------------------------------------------------
// SqliteDb::open
// ---------------------------------------------------------------------------
Result<SqliteDb, StoreErrorCode> SqliteDb::open(const std::string& path) {
    if (path.empty()) {
        return Result<SqliteDb, StoreErrorCode>(
            StoreErrorCode::InvalidInput, "Database path is empty");
    }

    SqliteDb self;
    int rc = sqlite3_open(path.c_str(), &self.db);
    if (rc != SQLITE_OK) {
        std::string msg = self.db ? sqlite3_errmsg(self.db) : "sqlite3_open failed";
        return Result<SqliteDb, StoreErrorCode>(StoreErrorCode::DatabaseError, msg);
    }

    auto cfg = self.configure();
    if (cfg.is_err()) {
        return Result<SqliteDb, StoreErrorCode>(cfg.error(), cfg.error_message());
    }

    auto schema = self.init_schema();
    if (schema.is_err()) {
        return Result<SqliteDb, StoreErrorCode>(schema.error(), schema.error_message());
    }

    return Result<SqliteDb, StoreErrorCode>(std::move(self));
}

// ---------------------------------------------------------------------------
// SqliteDb::configure — WAL mode, busy timeout, foreign keys
// ---------------------------------------------------------------------------
Result<void, StoreErrorCode> SqliteDb::configure() {
    // STORE-015: busy timeout prevents immediate SQLITE_BUSY
    // STORE-014: WAL journal mode — crash-safe, supports concurrent readers
    const char* pragmas =
        "PRAGMA journal_mode=WAL;"
        "PRAGMA busy_timeout=5000;"
        "PRAGMA foreign_keys=ON;";

    char* err = nullptr;
    int rc = sqlite3_exec(db, pragmas, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        std::string msg = err ? err : sqlite3_errmsg(db);
        if (err) sqlite3_free(err);
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, msg);
    }
    return Result<void, StoreErrorCode>();
}

// ---------------------------------------------------------------------------
// SqliteDb::init_schema — create tables and indexes; migration check
// ---------------------------------------------------------------------------
Result<void, StoreErrorCode> SqliteDb::init_schema() {
    // Check existing schema version
    sqlite3_stmt* stmt = nullptr;
    int ver = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version;", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            ver = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }

    // Version 0 = new database; version 1 = current; anything else = unsupported future
    if (ver == 1) {
        return Result<void, StoreErrorCode>(); // Already at current schema
    }
    if (ver > 1) {
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError,
            "Unsupported schema version — database was created by a newer RelayX build");
    }

    // STORE-010: Create schema version 1
    char* err = nullptr;
    int rc = sqlite3_exec(db, SCHEMA_DDL, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        std::string msg = err ? err : sqlite3_errmsg(db);
        if (err) sqlite3_free(err);
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, msg);
    }
    return Result<void, StoreErrorCode>();
}

} // namespace relayx
