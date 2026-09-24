#ifndef RELAYX_STORAGE_IPACKET_STORE_HPP
#define RELAYX_STORAGE_IPACKET_STORE_HPP

// STORE-001..011: Packet persistence interface and domain types.

#include "relayx/common/Result.hpp"
#include "relayx/common/Types.hpp"
#include "relayx/packet/Packet.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace relayx {

// STORE-009: Storage-layer error domain — distinct from PacketErrorCode.
enum class StoreErrorCode : uint8_t {
    OK = 0,
    DatabaseError,    // SQLite internal failure
    DuplicateEntry,   // message_id already exists
    NotFound,         // Requested record does not exist
    BlobTooLarge,     // Blob exceeds MAX_PACKET_SIZE
    InvalidInput,     // Empty/malformed argument or invalid state transition
    CapacityExceeded  // MAX_STORED_PACKETS or MAX_REPLAY_ENTRIES limit reached
};

// STORE-003: Packet forwarding state machine values.
// DELIVERED is terminal. EXPIRED is reserved for future explicit marking.
enum class DeliveryState : int {
    RECEIVED        = 0,  // Stored, not yet forwarded
    PENDING_FORWARD = 1,  // Selected for forwarding
    DELIVERED       = 2,  // Successfully forwarded
    EXPIRED         = 3   // Reserved — not used by Phase 3 purge (rows are deleted)
};

// Stored packet metadata plus its serialized BLOB.
struct PacketRecord {
    std::string          message_id;
    PacketType           packet_type;
    Priority             priority;
    std::string          origin_device;
    uint8_t              protocol_ver;
    uint64_t             created_at;
    uint64_t             expires_at;
    DeliveryState        state;
    std::vector<uint8_t> blob;       // Authoritative: Serializer::serialize() output
    uint64_t             received_at; // Local arrival timestamp — not part of protocol
};

// STORE-001..011: Abstract packet persistence contract.
class IPacketStore {
public:
    virtual ~IPacketStore() = default;

    // STORE-001,004,011,012: Store a serialized packet BLOB with metadata.
    // Returns DuplicateEntry if message_id already exists.
    // Returns BlobTooLarge if blob exceeds MAX_PACKET_SIZE.
    // Returns CapacityExceeded if MAX_STORED_PACKETS is reached.
    virtual Result<void, StoreErrorCode>
        insert(const std::string& message_id, const Packet& packet,
               const std::vector<uint8_t>& blob, uint64_t received_at) = 0;

    // STORE-002: Retrieve a packet record by message_id.
    virtual Result<PacketRecord, StoreErrorCode>
        get(const std::string& message_id) const = 0;

    // Check existence without loading the blob.
    virtual bool exists(const std::string& message_id) const = 0;

    // STORE-003,008: Transition delivery state.
    // DELIVERED is terminal — transitions from it are rejected.
    // RECEIVED -> DELIVERED is rejected (must pass through PENDING_FORWARD).
    virtual Result<void, StoreErrorCode>
        set_state(const std::string& message_id, DeliveryState state) = 0;

    // Return all records in a given delivery state.
    virtual Result<std::vector<PacketRecord>, StoreErrorCode>
        get_by_state(DeliveryState state) const = 0;

    // STORE-007: Delete all rows where expires_at < current_time.
    // Returns the number of deleted rows.
    virtual Result<int, StoreErrorCode> purge_expired(uint64_t current_time) = 0;

    // Total number of stored packets.
    virtual Result<int64_t, StoreErrorCode> count() const = 0;
};

} // namespace relayx

#endif // RELAYX_STORAGE_IPACKET_STORE_HPP
