#ifndef RELAYX_SIMULATOR_ROUTER_HPP
#define RELAYX_SIMULATOR_ROUTER_HPP

// Router.hpp — Phase 5 automated flood-forwarding engine.
//
// Router selects packets eligible for forwarding from a source SimNode and
// transmits them to every currently connected peer.  State transitions follow
// the existing RECEIVED → PENDING_FORWARD → DELIVERED contract defined in
// IPacketStore.  Failures leave the packet in PENDING_FORWARD so it can be
// retried on the next route_step() call without data loss.
//
// Forwarding eligibility:
//   • DeliveryState == RECEIVED
//   • packet.ttl() > 0
//   • packet.expires_at() > current_time  (clock skew tolerance not applied here)
//
// Per-hop mutations (relay-mutable fields, excluded from Ed25519 scope):
//   • ttl decremented by 1
//   • hop_count incremented by 1
//
// Gateway sync (RTE-FR-006):
//   Gateway nodes additionally track packets in RECEIVED state for upload.
//   RouterGatewaySync::acknowledge() transitions a packet to DELIVERED and
//   records the sync, simulating backend acknowledgement.
//
// Thread safety: none — Router is called synchronously from SimTopology::route_step().

#include "SimNode.hpp"
#include "SimTopology.hpp"
#include "relayx/common/Result.hpp"
#include "relayx/storage/IPacketStore.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace relayx {

// ── ForwardResult ──────────────────────────────────────────────────────────────

struct ForwardResult {
    int forwarded = 0;   // Packets successfully sent to at least one peer.
    int skipped   = 0;   // Packets with TTL==0 or expired — stored, not forwarded.
    int failed    = 0;   // Packets that failed to send to ALL peers (link/queue).
    int retried   = 0;   // Packets already in PENDING_FORWARD state (retry attempt).
};

// ── Router ────────────────────────────────────────────────────────────────────

class Router {
public:
    // Construct a router bound to src_node.  Connected peers are resolved from
    // the topology at each forward_all() call via the peer_ids list.
    // current_time_fn — injected clock (defaults to wall clock; testable).
    using ClockFn = std::function<uint64_t()>;

    explicit Router(SimNode& src_node, ClockFn clock_fn = {});

    // Forward all eligible packets from src_node to every connected peer in
    // peer_ids.  Returns aggregate forwarding statistics.
    ForwardResult forward_all(const std::vector<DeviceId>& peer_ids,
                              uint64_t current_time);

    // Retry packets stuck in PENDING_FORWARD state (e.g., after a link failure).
    // Behaviour is the same as forward_all() but queries PENDING_FORWARD state.
    ForwardResult retry_pending(const std::vector<DeviceId>& peer_ids,
                                uint64_t current_time);

private:
    // Internal: attempt to send pkt from src_node_ to all peer_ids.
    // Returns the number of peers the packet was successfully sent to.
    int send_to_peers(const Packet& pkt, const std::vector<DeviceId>& peer_ids);

    SimNode& src_node_;
};

// ── RouterGatewaySync ─────────────────────────────────────────────────────────

// Simulates backend acknowledgement for gateway nodes (RTE-FR-006).
// Enumerates RECEIVED packets on a gateway node; acknowledge() transitions
// each packet to DELIVERED, simulating a successful backend sync.
class RouterGatewaySync {
public:
    // Returns the message_ids of all RECEIVED packets on the gateway node.
    static std::vector<std::string> pending_sync(SimNode& gateway);

    // Acknowledge a batch of message_ids as synced — transitions each from
    // PENDING_FORWARD → DELIVERED.  Silently skips unknown or already-delivered ids.
    // Returns the number of packets successfully acknowledged.
    static int acknowledge(SimNode& gateway, const std::vector<std::string>& message_ids);
};

} // namespace relayx

#endif // RELAYX_SIMULATOR_ROUTER_HPP
