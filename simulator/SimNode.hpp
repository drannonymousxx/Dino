#ifndef RELAYX_SIMULATOR_SIM_NODE_HPP
#define RELAYX_SIMULATOR_SIM_NODE_HPP

// SimNode.hpp — Simulated mesh node owning the full Phase 1–3 stack.
//
// Each SimNode owns:
//   - A DeviceIdentity (Ed25519 key pair, deterministic DeviceId)
//   - A MemoryKeyStore storing its local identity
//   - A SqliteStore (opened at a caller-specified db_path)
//   - A MemoryReplayFilter (rehydrated from SqliteStore on create)
//   - A DefaultTrustPolicy
//   - A unique_ptr<ITransport> (always a SimTransport in Phase 4)
//
// Inbound security pipeline (on_bytes_received):
//   raw bytes
//     → Serializer::deserialize()          (reject malformed/truncated)
//     → PacketValidator::validate()         (reject invalid fields)
//     → TTL check for forward eligibility  (TTL==0 → local-only; NOT a rejection)
//     → compute replay_id                  (version-specific, see impl)
//     → MemoryReplayFilter check           (reject duplicate/expired/future)
//     → [V2] DefaultTrustPolicy::is_trusted()  (reject mismatched identity)
//     → [V2] CryptoEngine::verify_signature()  (reject invalid signature)
//     → SqliteStore::insert()              (reject oversized/capacity/duplicate)
//     → IReplayStore::mark_seen()          (persist hash)
//     → MemoryReplayFilter::mark_seen()    (fast path for future checks)
//
// Relay nodes do NOT decrypt the V2 payload — the Ed25519 signature covers the
// ciphertext, so authenticity is verified without decryption. Decryption is the
// final destination's responsibility (future phase).
//
// TTL=0 is a VALID protocol state (local delivery only). Packets with TTL==0
// are stored but not eligible for forwarding by the simulation driver.
//
// Forwarding (Phase 4 manual):
//   The simulation driver calls send_packet(peer, packet) explicitly.
//   Before calling, the driver must:
//     1. set_state(PENDING_FORWARD)
//     2. Decrement packet.ttl() by 1 and increment packet.hop_count() by 1
//        (these are relay-mutable fields per SECURITY.md, excluded from signature)
//     3. Call send_packet(next_hop_id, modified_packet)
//     4. On OK: set_state(DELIVERED) — "delivered to transport layer"
//     5. On error: leave state as PENDING_FORWARD for retry (Phase 5 scope)
//
// Persistence / replay partial-failure recovery:
//   On startup, after IReplayStore::load_into(), get_by_state(RECEIVED) is
//   queried and each stored packet's replay_id is re-added to the memory filter.
//   This reconciles any gap where insert() succeeded but mark_seen() failed.

#include "relayx/transport/ITransport.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/crypto/IKeyStore.hpp"
#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/crypto/TrustPolicy.hpp"
#include "relayx/storage/SqliteStore.hpp"
#include "relayx/common/Result.hpp"
#include "relayx/packet/Packet.hpp"

#include <memory>
#include <string>

namespace relayx {

class SimNode {
public:
    // Factory. Takes ownership of transport. Opens SqliteStore at db_path.
    // Returns a heap-allocated shared_ptr so that the this-capturing transport
    // callback is always valid — SimNode must never be moved after construction.
    // On failure, all resources are released before returning the error.
    static Result<std::shared_ptr<SimNode>, StoreErrorCode> create(
        DeviceIdentity identity,
        std::unique_ptr<ITransport> transport,
        const std::string& db_path,
        bool is_gateway = false);

    // Not copyable or movable. The transport's ReceiveCallback captures `this`;
    // moving the node would make `this` stale. Always access via shared_ptr.
    SimNode(const SimNode&) = delete;
    SimNode& operator=(const SimNode&) = delete;
    SimNode(SimNode&&) = delete;
    SimNode& operator=(SimNode&&) = delete;

    ~SimNode() = default;

    // Send a packet to a directly connected peer via transport.
    // Serializes the packet; returns TransportErrorCode on failure.
    // Does NOT modify packet state — caller is responsible for set_state transitions.
    [[nodiscard]] Result<void, TransportErrorCode>
        send_packet(const DeviceId& peer_id, const Packet& packet);

    // Accessors for simulation driver and tests.
    [[nodiscard]] const DeviceId& device_id() const noexcept;
    [[nodiscard]] bool is_gateway() const noexcept { return is_gateway_; }
    [[nodiscard]] IPacketStore& packet_store() noexcept { return store_; }
    [[nodiscard]] IReplayStore& replay_store() noexcept { return store_; }
    [[nodiscard]] ITransport& transport() noexcept { return *transport_; }

private:
    // Private constructor — use create().
    SimNode(DeviceIdentity identity,
            std::unique_ptr<ITransport> transport,
            SqliteStore store,
            bool is_gateway);

    // Inbound handler registered as the transport's ReceiveCallback.
    void on_bytes_received(const DeviceId& peer_id,
                           const std::vector<uint8_t>& bytes);

    // Compute a version-appropriate replay identifier from a deserialized packet.
    // V1: "v1:" + origin_device_id + ":" + created_at + ":" + expires_at
    // V2: "v2:" + hex(nonce)  — 24-byte CSPRNG nonce guarantees uniqueness
    static std::string compute_replay_id(const Packet& packet);

    DeviceIdentity     identity_;
    MemoryKeyStore     key_store_;
    SqliteStore        store_;
    MemoryReplayFilter replay_;
    DefaultTrustPolicy trust_;
    std::unique_ptr<ITransport> transport_;
    bool               is_gateway_;
};

} // namespace relayx

#endif // RELAYX_SIMULATOR_SIM_NODE_HPP
