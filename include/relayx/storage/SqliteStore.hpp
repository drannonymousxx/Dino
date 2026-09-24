#ifndef RELAYX_STORAGE_SQLITE_STORE_HPP
#define RELAYX_STORAGE_SQLITE_STORE_HPP

// STORE-001..015: Concrete SQLite-backed store implementing IPacketStore and IReplayStore.
//
// Uses WAL journal mode, 5-second busy timeout, and foreign-key enforcement.
// Schema is versioned via PRAGMA user_version (current: 1).
// Single writer/reader assumed in Phase 3 — not thread-safe at the C++ level.
// Private keys are NEVER stored here.

#include "relayx/storage/IPacketStore.hpp"
#include "relayx/storage/IReplayStore.hpp"

#include <string>

// Forward-declare opaque SQLite handle to keep sqlite3.h out of the public API.
struct sqlite3;

namespace relayx {

class SqliteStore : public IPacketStore, public IReplayStore {
public:
    SqliteStore() = default;
    ~SqliteStore();
    SqliteStore(const SqliteStore&) = delete;
    SqliteStore& operator=(const SqliteStore&) = delete;
    SqliteStore(SqliteStore&& o) noexcept;
    SqliteStore& operator=(SqliteStore&& o) noexcept;

    // Open (or create) a database at path.
    // Applies WAL mode, busy timeout, foreign keys, and initialises the schema.
    static Result<SqliteStore, StoreErrorCode> open(const std::string& path);

    // IPacketStore
    Result<void, StoreErrorCode>
        insert(const std::string& message_id, const Packet& packet,
               const std::vector<uint8_t>& blob, uint64_t received_at) override;

    Result<PacketRecord, StoreErrorCode>
        get(const std::string& message_id) const override;

    bool exists(const std::string& message_id) const override;

    Result<void, StoreErrorCode>
        set_state(const std::string& message_id, DeliveryState state) override;

    Result<std::vector<PacketRecord>, StoreErrorCode>
        get_by_state(DeliveryState state) const override;

    Result<int, StoreErrorCode> purge_expired(uint64_t current_time) override;
    Result<int64_t, StoreErrorCode> count() const override;

    // IReplayStore
    Result<void, StoreErrorCode>
        mark_seen(const std::string& replay_hash, uint64_t expires_at) override;

    bool is_seen(const std::string& replay_hash, uint64_t current_time) const override;

    Result<void, StoreErrorCode>
        load_into(IReplayFilter& filter, uint64_t current_time) const override;

    Result<int, StoreErrorCode> purge_expired_replay(uint64_t current_time) override;

private:
    explicit SqliteStore(sqlite3* db) noexcept : db_(db) {}
    sqlite3* db_ = nullptr;
};

} // namespace relayx

#endif // RELAYX_STORAGE_SQLITE_STORE_HPP
