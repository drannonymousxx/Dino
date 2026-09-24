// SqliteStore.cpp — concrete SQLite storage implementation for packet and replay persistence.
// STORE-001..015

#include "relayx/storage/SqliteStore.hpp"
#include "SqliteDb.hpp"
#include "relayx/common/Constants.hpp"

#include <sqlite3.h>
#include <utility>
#include <vector>
#include <string>

namespace relayx {

namespace {
struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;
    ~StmtGuard() { if (stmt) sqlite3_finalize(stmt); }
};
} // namespace

// ---------------------------------------------------------------------------
// Destructor & Move Operations
// ---------------------------------------------------------------------------
SqliteStore::~SqliteStore() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

SqliteStore::SqliteStore(SqliteStore&& o) noexcept : db_(o.db_) {
    o.db_ = nullptr;
}

SqliteStore& SqliteStore::operator=(SqliteStore&& o) noexcept {
    if (this != &o) {
        if (db_) {
            sqlite3_close(db_);
        }
        db_ = o.db_;
        o.db_ = nullptr;
    }
    return *this;
}

// ---------------------------------------------------------------------------
// open factory
// ---------------------------------------------------------------------------
Result<SqliteStore, StoreErrorCode> SqliteStore::open(const std::string& path) {
    auto db_res = SqliteDb::open(path);
    if (db_res.is_err()) {
        return Result<SqliteStore, StoreErrorCode>(db_res.error(), db_res.error_message());
    }
    SqliteDb db = std::move(db_res.value());
    return Result<SqliteStore, StoreErrorCode>(SqliteStore(db.release()));
}

// ---------------------------------------------------------------------------
// IPacketStore Implementation
// ---------------------------------------------------------------------------

Result<void, StoreErrorCode> SqliteStore::insert(
    const std::string& message_id,
    const Packet& packet,
    const std::vector<uint8_t>& blob,
    uint64_t received_at)
{
    if (message_id.empty()) {
        return Result<void, StoreErrorCode>(StoreErrorCode::InvalidInput, "Empty message_id");
    }
    if (blob.size() > MAX_PACKET_SIZE) {
        return Result<void, StoreErrorCode>(StoreErrorCode::BlobTooLarge, "BLOB size exceeds MAX_PACKET_SIZE");
    }

    auto count_res = count();
    if (count_res.is_ok() && count_res.value() >= static_cast<int64_t>(MAX_STORED_PACKETS)) {
        return Result<void, StoreErrorCode>(StoreErrorCode::CapacityExceeded, "MAX_STORED_PACKETS reached");
    }

    const char* sql =
        "INSERT INTO packets(message_id, packet_type, priority, origin_device, protocol_ver, "
        "created_at, expires_at, state, blob, received_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }

    sqlite3_bind_text(guard.stmt, 1, message_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(guard.stmt, 2, static_cast<int>(packet.packet_type()));
    sqlite3_bind_int(guard.stmt, 3, static_cast<int>(packet.priority()));
    sqlite3_bind_text(guard.stmt, 4, packet.origin_device_id().value().c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(guard.stmt, 5, static_cast<int>(packet.protocol_version().value()));
    sqlite3_bind_int64(guard.stmt, 6, static_cast<sqlite3_int64>(packet.created_at()));
    sqlite3_bind_int64(guard.stmt, 7, static_cast<sqlite3_int64>(packet.expires_at()));
    sqlite3_bind_int(guard.stmt, 8, static_cast<int>(DeliveryState::RECEIVED));
    sqlite3_bind_blob(guard.stmt, 9, blob.data(), static_cast<int>(blob.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(guard.stmt, 10, static_cast<sqlite3_int64>(received_at));


    int rc = sqlite3_step(guard.stmt);
    if (rc == SQLITE_DONE) {
        return Result<void, StoreErrorCode>();
    }
    if (rc == SQLITE_CONSTRAINT) {
        return Result<void, StoreErrorCode>(StoreErrorCode::DuplicateEntry, "Duplicate message_id");
    }
    return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

Result<PacketRecord, StoreErrorCode> SqliteStore::get(const std::string& message_id) const {
    if (message_id.empty()) {
        return Result<PacketRecord, StoreErrorCode>(StoreErrorCode::InvalidInput, "Empty message_id");
    }

    const char* sql =
        "SELECT message_id, packet_type, priority, origin_device, protocol_ver, "
        "created_at, expires_at, state, blob, received_at FROM packets WHERE message_id = ?;";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<PacketRecord, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }

    sqlite3_bind_text(guard.stmt, 1, message_id.c_str(), -1, SQLITE_TRANSIENT);

    int rc = sqlite3_step(guard.stmt);
    if (rc == SQLITE_ROW) {
        PacketRecord rec;
        rec.message_id = reinterpret_cast<const char*>(sqlite3_column_text(guard.stmt, 0));
        rec.packet_type = static_cast<PacketType>(sqlite3_column_int(guard.stmt, 1));
        rec.priority = static_cast<Priority>(sqlite3_column_int(guard.stmt, 2));
        rec.origin_device = reinterpret_cast<const char*>(sqlite3_column_text(guard.stmt, 3));
        rec.protocol_ver = static_cast<uint8_t>(sqlite3_column_int(guard.stmt, 4));
        rec.created_at = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 5));
        rec.expires_at = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 6));
        rec.state = static_cast<DeliveryState>(sqlite3_column_int(guard.stmt, 7));

        const void* blob_ptr = sqlite3_column_blob(guard.stmt, 8);
        int blob_bytes = sqlite3_column_bytes(guard.stmt, 8);
        if (blob_ptr && blob_bytes > 0) {
            const uint8_t* byte_ptr = static_cast<const uint8_t*>(blob_ptr);
            rec.blob.assign(byte_ptr, byte_ptr + blob_bytes);
        }

        rec.received_at = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 9));
        return Result<PacketRecord, StoreErrorCode>(std::move(rec));
    }
    if (rc == SQLITE_DONE) {
        return Result<PacketRecord, StoreErrorCode>(StoreErrorCode::NotFound, "Packet not found");
    }
    return Result<PacketRecord, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

bool SqliteStore::exists(const std::string& message_id) const {
    if (message_id.empty()) return false;
    const char* sql = "SELECT 1 FROM packets WHERE message_id = ?;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(guard.stmt, 1, message_id.c_str(), -1, SQLITE_TRANSIENT);
    return sqlite3_step(guard.stmt) == SQLITE_ROW;
}

Result<void, StoreErrorCode> SqliteStore::set_state(const std::string& message_id, DeliveryState new_state) {
    if (message_id.empty()) {
        return Result<void, StoreErrorCode>(StoreErrorCode::InvalidInput, "Empty message_id");
    }

    auto existing = get(message_id);
    if (existing.is_err()) {
        return Result<void, StoreErrorCode>(existing.error(), existing.error_message());
    }

    DeliveryState current_state = existing.value().state;
    if (current_state == DeliveryState::DELIVERED) {
        return Result<void, StoreErrorCode>(StoreErrorCode::InvalidInput, "DELIVERED state is terminal");
    }
    if (current_state == DeliveryState::RECEIVED && new_state == DeliveryState::DELIVERED) {
        return Result<void, StoreErrorCode>(StoreErrorCode::InvalidInput, "Transition RECEIVED -> DELIVERED requires PENDING_FORWARD state first");
    }

    const char* sql = "UPDATE packets SET state = ? WHERE message_id = ?;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    sqlite3_bind_int(guard.stmt, 1, static_cast<int>(new_state));
    sqlite3_bind_text(guard.stmt, 2, message_id.c_str(), -1, SQLITE_TRANSIENT);

    if (sqlite3_step(guard.stmt) == SQLITE_DONE) {
        return Result<void, StoreErrorCode>();
    }
    return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

Result<std::vector<PacketRecord>, StoreErrorCode> SqliteStore::get_by_state(DeliveryState state) const {
    const char* sql =
        "SELECT message_id, packet_type, priority, origin_device, protocol_ver, "
        "created_at, expires_at, state, blob, received_at FROM packets WHERE state = ?;";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<std::vector<PacketRecord>, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }

    sqlite3_bind_int(guard.stmt, 1, static_cast<int>(state));

    std::vector<PacketRecord> records;
    while (sqlite3_step(guard.stmt) == SQLITE_ROW) {
        PacketRecord rec;
        rec.message_id = reinterpret_cast<const char*>(sqlite3_column_text(guard.stmt, 0));
        rec.packet_type = static_cast<PacketType>(sqlite3_column_int(guard.stmt, 1));
        rec.priority = static_cast<Priority>(sqlite3_column_int(guard.stmt, 2));
        rec.origin_device = reinterpret_cast<const char*>(sqlite3_column_text(guard.stmt, 3));
        rec.protocol_ver = static_cast<uint8_t>(sqlite3_column_int(guard.stmt, 4));
        rec.created_at = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 5));
        rec.expires_at = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 6));
        rec.state = static_cast<DeliveryState>(sqlite3_column_int(guard.stmt, 7));

        const void* blob_ptr = sqlite3_column_blob(guard.stmt, 8);
        int blob_bytes = sqlite3_column_bytes(guard.stmt, 8);
        if (blob_ptr && blob_bytes > 0) {
            const uint8_t* byte_ptr = static_cast<const uint8_t*>(blob_ptr);
            rec.blob.assign(byte_ptr, byte_ptr + blob_bytes);
        }

        rec.received_at = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 9));
        records.push_back(std::move(rec));
    }

    return Result<std::vector<PacketRecord>, StoreErrorCode>(std::move(records));
}

Result<int, StoreErrorCode> SqliteStore::purge_expired(uint64_t current_time) {
    const char* sql = "DELETE FROM packets WHERE expires_at < ?;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<int, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    sqlite3_bind_int64(guard.stmt, 1, static_cast<sqlite3_int64>(current_time));

    if (sqlite3_step(guard.stmt) == SQLITE_DONE) {
        int deleted = sqlite3_changes(db_);
        return Result<int, StoreErrorCode>(deleted);
    }
    return Result<int, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

Result<int64_t, StoreErrorCode> SqliteStore::count() const {
    const char* sql = "SELECT COUNT(*) FROM packets;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<int64_t, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    if (sqlite3_step(guard.stmt) == SQLITE_ROW) {
        int64_t cnt = sqlite3_column_int64(guard.stmt, 0);
        return Result<int64_t, StoreErrorCode>(cnt);
    }
    return Result<int64_t, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

// ---------------------------------------------------------------------------
// IReplayStore Implementation
// ---------------------------------------------------------------------------

Result<void, StoreErrorCode> SqliteStore::mark_seen(const std::string& replay_hash, uint64_t expires_at) {
    if (replay_hash.empty()) {
        return Result<void, StoreErrorCode>(StoreErrorCode::InvalidInput, "Empty replay_hash");
    }

    if (!is_seen(replay_hash, 0)) {
        const char* count_sql = "SELECT COUNT(*) FROM replay_hashes;";
        StmtGuard count_guard;
        if (sqlite3_prepare_v2(db_, count_sql, -1, &count_guard.stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(count_guard.stmt) == SQLITE_ROW) {
                int64_t cnt = sqlite3_column_int64(count_guard.stmt, 0);
                if (cnt >= static_cast<int64_t>(MAX_REPLAY_ENTRIES)) {
                    return Result<void, StoreErrorCode>(StoreErrorCode::CapacityExceeded, "MAX_REPLAY_ENTRIES reached");
                }
            }
        }
    }

    const char* sql = "INSERT OR REPLACE INTO replay_hashes(replay_hash, expires_at) VALUES(?, ?);";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    sqlite3_bind_text(guard.stmt, 1, replay_hash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(guard.stmt, 2, static_cast<sqlite3_int64>(expires_at));

    if (sqlite3_step(guard.stmt) == SQLITE_DONE) {
        return Result<void, StoreErrorCode>();
    }
    return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

bool SqliteStore::is_seen(const std::string& replay_hash, uint64_t current_time) const {
    if (replay_hash.empty()) return false;
    const char* sql = "SELECT expires_at FROM replay_hashes WHERE replay_hash = ?;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(guard.stmt, 1, replay_hash.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(guard.stmt) == SQLITE_ROW) {
        uint64_t exp = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 0));
        return exp >= current_time;
    }
    return false;
}

Result<void, StoreErrorCode> SqliteStore::load_into(IReplayFilter& filter, uint64_t current_time) const {
    const char* sql = "SELECT replay_hash, expires_at FROM replay_hashes WHERE expires_at >= ?;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<void, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    sqlite3_bind_int64(guard.stmt, 1, static_cast<sqlite3_int64>(current_time));

    while (sqlite3_step(guard.stmt) == SQLITE_ROW) {
        std::string hash = reinterpret_cast<const char*>(sqlite3_column_text(guard.stmt, 0));
        uint64_t exp = static_cast<uint64_t>(sqlite3_column_int64(guard.stmt, 1));
        filter.mark_seen(hash, exp);
    }
    return Result<void, StoreErrorCode>();
}

Result<int, StoreErrorCode> SqliteStore::purge_expired_replay(uint64_t current_time) {
    const char* sql = "DELETE FROM replay_hashes WHERE expires_at < ?;";
    StmtGuard guard;
    if (sqlite3_prepare_v2(db_, sql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        return Result<int, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    sqlite3_bind_int64(guard.stmt, 1, static_cast<sqlite3_int64>(current_time));

    if (sqlite3_step(guard.stmt) == SQLITE_DONE) {
        int deleted = sqlite3_changes(db_);
        return Result<int, StoreErrorCode>(deleted);
    }
    return Result<int, StoreErrorCode>(StoreErrorCode::DatabaseError, sqlite3_errmsg(db_));
}

} // namespace relayx
