// SimNode.cpp — Simulated mesh node implementation.
// See SimNode.hpp for the complete ownership, security pipeline and forwarding contract.

#include "SimNode.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/common/ProtocolVersion.hpp"
#include "relayx/common/Constants.hpp"

#include <sstream>
#include <iomanip>
#include <chrono>
#include <cstdint>

namespace relayx {

namespace {

// Hex-encode a byte buffer into a lowercase ASCII string.
std::string hex_encode(const std::vector<uint8_t>& bytes) {
    std::ostringstream ss;
    ss << std::hex << std::setfill('0');
    for (uint8_t b : bytes) {
        ss << std::setw(2) << static_cast<unsigned>(b);
    }
    return ss.str();
}

// Current wall-clock time as UTC Unix epoch seconds.
uint64_t now_epoch() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
}

} // namespace

// ── Private constructor ───────────────────────────────────────────────────────

SimNode::SimNode(DeviceIdentity identity,
                 std::unique_ptr<ITransport> transport,
                 SqliteStore store,
                 bool is_gateway)
    : identity_(std::move(identity)),
      store_(std::move(store)),
      transport_(std::move(transport)),
      is_gateway_(is_gateway)
{
    // Store local identity in the key store.
    key_store_.set_local_identity(identity_);

    // Register inbound callback. The lambda captures this (SimNode*).
    // Safety: transport_ (unique_ptr) is owned by this node. The callback fires
    // only when SimTopology::step() calls flush — always from within a live
    // SimNode context. The transport destructor clears the callback before any
    // SimNode member is destroyed (see SimTransport::~SimTransport).
    transport_->set_receive_callback(
        [this](const DeviceId& peer_id, const std::vector<uint8_t>& bytes) {
            on_bytes_received(peer_id, bytes);
        }
    );
}

// ── Factory ───────────────────────────────────────────────────────────────────

Result<std::shared_ptr<SimNode>, StoreErrorCode> SimNode::create(
    DeviceIdentity identity,
    std::unique_ptr<ITransport> transport,
    const std::string& db_path,
    bool is_gateway)
{
    // Open (or reopen) per-node SQLite database.
    auto store_res = SqliteStore::open(db_path);
    if (store_res.is_err()) {
        return Result<std::shared_ptr<SimNode>, StoreErrorCode>(
            store_res.error(), store_res.error_message());
    }
    SqliteStore store = std::move(store_res.value());

    // Heap-allocate the node via new so that `this` is stable before the
    // ReceiveCallback lambda is registered in the private constructor.
    // SimNode is deliberately non-movable to prevent stale-this captures.
    auto node = std::shared_ptr<SimNode>(
        new SimNode(std::move(identity), std::move(transport),
                    std::move(store), is_gateway)
    );

    // Startup: rehydrate MemoryReplayFilter from persisted replay hashes.
    uint64_t now = now_epoch();
    node->store_.load_into(node->replay_, now);

    // Startup reconciliation: for each already-stored packet, ensure its
    // replay_id is in the memory filter. This recovers from any partial write
    // where insert() succeeded but mark_seen() failed in a previous session.
    auto stored_res = node->store_.get_by_state(DeliveryState::RECEIVED);
    if (stored_res.is_ok()) {
        for (const auto& rec : stored_res.value()) {
            // Re-deserialize the stored blob to recover replay_id.
            auto pkt_res = Serializer::deserialize(rec.blob.data(), rec.blob.size());
            if (pkt_res.is_ok()) {
                std::string replay_id = compute_replay_id(pkt_res.value());
                if (!replay_id.empty()) {
                    node->replay_.mark_seen(replay_id, rec.expires_at);
                }
            }
        }
    }
    // Also reconcile PENDING_FORWARD packets (received but not yet delivered).
    auto pending_res = node->store_.get_by_state(DeliveryState::PENDING_FORWARD);
    if (pending_res.is_ok()) {
        for (const auto& rec : pending_res.value()) {
            auto pkt_res = Serializer::deserialize(rec.blob.data(), rec.blob.size());
            if (pkt_res.is_ok()) {
                std::string replay_id = compute_replay_id(pkt_res.value());
                if (!replay_id.empty()) {
                    node->replay_.mark_seen(replay_id, rec.expires_at);
                }
            }
        }
    }

    return Result<std::shared_ptr<SimNode>, StoreErrorCode>(std::move(node));
}

// ── Public API ────────────────────────────────────────────────────────────────

const DeviceId& SimNode::device_id() const noexcept {
    return identity_.device_id();
}

Result<void, TransportErrorCode>
SimNode::send_packet(const DeviceId& peer_id, const Packet& packet) {
    auto ser_res = Serializer::serialize(packet);
    if (ser_res.is_err()) {
        // Serialization failure (e.g., packet too large, missing V2 fields).
        return Result<void, TransportErrorCode>(TransportErrorCode::SendFailed);
    }
    return transport_->send(peer_id, ser_res.value());
}

// ── Inbound pipeline ──────────────────────────────────────────────────────────

void SimNode::on_bytes_received(const DeviceId& /*peer_id*/,
                                const std::vector<uint8_t>& bytes)
{
    // Step 1: Allocation-safe deserialization.
    auto deser_res = Serializer::deserialize(bytes.data(), bytes.size());
    if (deser_res.is_err()) {
        return; // Malformed/truncated — silently discard.
    }
    const Packet& pkt = deser_res.value();

    // Step 2: Structural validation (TTL bounds, timestamps, DeviceId, etc.).
    auto val_res = PacketValidator::validate(pkt);
    if (val_res.is_err()) {
        return; // Invalid fields — discard.
    }

    // Step 3: Compute replay identifier (version-specific).
    std::string replay_id = compute_replay_id(pkt);
    if (replay_id.empty()) {
        return; // Cannot compute replay id — discard defensively.
    }

    // Step 4: Replay / expiry / clock-skew check.
    uint64_t now = now_epoch();
    if (replay_.is_duplicate_or_invalid(replay_id,
                                         pkt.created_at(),
                                         pkt.expires_at(),
                                         now)) {
        return; // Duplicate, expired or future-beyond-skew — discard.
    }

    // Step 5 (V2 only): Trust policy and signature verification.
    // Relay nodes verify the Ed25519 signature, which covers the ciphertext.
    // Decryption is NOT performed — that is the final destination's responsibility.
    if (pkt.protocol_version().value() == 2) {
        if (!trust_.is_trusted(pkt.origin_device_id(), pkt.public_key())) {
            return; // DeviceId ↔ PublicKey binding is invalid — discard.
        }
        auto verify_res = CryptoEngine::verify_signature(pkt, pkt.public_key());
        if (verify_res.is_err()) {
            return; // Invalid or absent Ed25519 signature — discard.
        }
    }

    // Step 6: Persist the packet BLOB.
    auto ser_res = Serializer::serialize(pkt);
    if (ser_res.is_err()) {
        return; // Cannot re-serialize the just-deserialized packet — discard.
    }

    // Use replay_id as the message_id key. It is the stable unique identifier for
    // this wire frame: for V2 it is "v2:<hex-nonce>", for V1 it is
    // "v1:<origin>:<created_at>:<expires_at>". Startup reconciliation in create()
    // rehydrates the memory filter using the same key from stored blobs.
    auto insert_res = store_.insert(replay_id, pkt, ser_res.value(), now);
    if (insert_res.is_err()) {
        // DuplicateEntry: already stored (idempotent). All other errors: discard.
        // In either case, do not mark_seen again — it was already recorded.
        return;
    }

    // Step 7: Persist replay hash.
    // If this fails, the in-memory filter still blocks re-delivery in this session.
    // On restart, startup reconciliation (in create()) will recover the gap.
    store_.mark_seen(replay_id, pkt.expires_at());

    // Step 8: Update in-memory filter (fast path for future duplicate checks).
    replay_.mark_seen(replay_id, pkt.expires_at());

    // Packet is now stored as DeliveryState::RECEIVED.
    // TTL-based forwarding eligibility: the simulation driver reads
    // get_by_state(RECEIVED) and decides whether to forward (Phase 4 manual;
    // Phase 5 will automate this).
}

// ── Replay ID computation ─────────────────────────────────────────────────────

std::string SimNode::compute_replay_id(const Packet& packet) {
    if (packet.protocol_version().value() == 2) {
        // V2: 24-byte CSPRNG nonce guarantees per-packet uniqueness.
        if (packet.nonce().size() != NONCE_SIZE) {
            return {}; // V2 packet without valid nonce — treat as unidentifiable.
        }
        return "v2:" + hex_encode(packet.nonce());
    }

    // V1: No nonce. Use origin + time window as a best-effort identifier.
    // Two V1 packets from the same sender within the same second with identical
    // timestamps would collide; in practice this is prevented by the fact that
    // created_at uses UTC epoch seconds and MESSAGE payloads embed a UUID.
    // V1 is deprecated (CURRENT_VERSION=2) and this limitation is acceptable
    // for Phase 4 simulation.
    return "v1:"
         + packet.origin_device_id().value()
         + ":" + std::to_string(packet.created_at())
         + ":" + std::to_string(packet.expires_at());
}

} // namespace relayx
