// Router.cpp — Phase 5 automated flood-forwarding engine.
// See Router.hpp for the forwarding contract and state transition rules.

#include "Router.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/storage/IPacketStore.hpp"

#include <chrono>
#include <cstdint>

namespace relayx {

// ── Router ────────────────────────────────────────────────────────────────────

Router::Router(SimNode& src_node, ClockFn clock_fn)
    : src_node_(src_node)
{
    (void)clock_fn; // reserved for future injection; currently unused.
}

int Router::send_to_peers(const Packet& pkt, const std::vector<DeviceId>& peer_ids) {
    int sent = 0;
    for (const auto& peer : peer_ids) {
        // Skip self.
        if (peer.value() == src_node_.device_id().value()) continue;
        // Skip unconnected peers.
        if (!src_node_.transport().is_connected(peer)) continue;

        auto result = src_node_.send_packet(peer, pkt);
        if (result.is_ok()) {
            ++sent;
        }
        // QueueFull or SendFailed — leave packet in PENDING_FORWARD for retry.
    }
    return sent;
}

ForwardResult Router::forward_all(const std::vector<DeviceId>& peer_ids,
                                  uint64_t current_time) {
    ForwardResult stats{};

    auto received_res = src_node_.packet_store().get_by_state(DeliveryState::RECEIVED);
    if (received_res.is_err()) return stats;

    for (const auto& rec : received_res.value()) {
        // Skip expired packets.
        if (rec.expires_at <= current_time) {
            ++stats.skipped;
            continue;
        }

        // Deserialize to inspect TTL.
        auto pkt_res = Serializer::deserialize(rec.blob.data(), rec.blob.size());
        if (pkt_res.is_err()) {
            ++stats.skipped;
            continue;
        }

        Packet fwd = pkt_res.value();

        // TTL==0 → local delivery only; do not forward.
        if (fwd.ttl() == 0) {
            ++stats.skipped;
            continue;
        }

        // Transition to PENDING_FORWARD before sending (guards against double-send
        // if the process is interrupted between send and state update).
        auto state_res = src_node_.packet_store().set_state(
            rec.message_id, DeliveryState::PENDING_FORWARD);
        if (state_res.is_err()) {
            // Already DELIVERED or invalid — skip.
            ++stats.skipped;
            continue;
        }

        // Apply relay-mutable fields (excluded from Ed25519 scope per SECURITY.md).
        fwd.set_ttl(fwd.ttl() - 1);
        fwd.set_hop_count(fwd.hop_count() + 1);

        int sent_count = send_to_peers(fwd, peer_ids);
        if (sent_count > 0) {
            // Successfully delivered to at least one peer — mark DELIVERED.
            src_node_.packet_store().set_state(rec.message_id, DeliveryState::DELIVERED);
            ++stats.forwarded;
        } else {
            // No peer was reachable — leave in PENDING_FORWARD for retry.
            ++stats.failed;
        }
    }

    return stats;
}

ForwardResult Router::retry_pending(const std::vector<DeviceId>& peer_ids,
                                    uint64_t current_time) {
    ForwardResult stats{};

    auto pending_res = src_node_.packet_store().get_by_state(DeliveryState::PENDING_FORWARD);
    if (pending_res.is_err()) return stats;

    for (const auto& rec : pending_res.value()) {
        ++stats.retried;

        // Skip expired.
        if (rec.expires_at <= current_time) {
            ++stats.skipped;
            continue;
        }

        auto pkt_res = Serializer::deserialize(rec.blob.data(), rec.blob.size());
        if (pkt_res.is_err()) {
            ++stats.skipped;
            continue;
        }

        Packet fwd = pkt_res.value();
        if (fwd.ttl() == 0) {
            ++stats.skipped;
            continue;
        }

        // Note: already in PENDING_FORWARD — don't re-decrement TTL.
        // The stored blob has the ORIGINAL TTL; we must decrement for the wire.
        fwd.set_ttl(fwd.ttl() - 1);
        fwd.set_hop_count(fwd.hop_count() + 1);

        int sent_count = send_to_peers(fwd, peer_ids);
        if (sent_count > 0) {
            src_node_.packet_store().set_state(rec.message_id, DeliveryState::DELIVERED);
            ++stats.forwarded;
        } else {
            ++stats.failed;
        }
    }

    return stats;
}

// ── RouterGatewaySync ─────────────────────────────────────────────────────────

std::vector<std::string> RouterGatewaySync::pending_sync(SimNode& gateway) {
    std::vector<std::string> ids;
    auto res = gateway.packet_store().get_by_state(DeliveryState::RECEIVED);
    if (res.is_err()) return ids;
    for (const auto& rec : res.value()) {
        ids.push_back(rec.message_id);
    }
    return ids;
}

int RouterGatewaySync::acknowledge(SimNode& gateway,
                                   const std::vector<std::string>& message_ids) {
    int count = 0;
    for (const auto& id : message_ids) {
        // Transition RECEIVED → PENDING_FORWARD → DELIVERED.
        // set_state rejects RECEIVED→DELIVERED directly, so two steps needed.
        auto r1 = gateway.packet_store().set_state(id, DeliveryState::PENDING_FORWARD);
        if (r1.is_err()) continue; // Already delivered or invalid.
        auto r2 = gateway.packet_store().set_state(id, DeliveryState::DELIVERED);
        if (r2.is_ok()) ++count;
    }
    return count;
}

} // namespace relayx
