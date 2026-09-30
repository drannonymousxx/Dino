#ifndef RELAYX_SIMULATOR_SIM_TRANSPORT_HPP
#define RELAYX_SIMULATOR_SIM_TRANSPORT_HPP

// SimTransport.hpp — In-process, queue-backed ITransport implementation.
//
// Ownership and lifetime:
//   SimTransport is owned exclusively by SimNode (via unique_ptr<ITransport>).
//   SimTopology holds non-owning raw SimTransport* pointers solely for link
//   management (add_peer / set_connected / flush_all). These raw pointers are
//   valid for the lifetime of their owning SimNode, which is managed by
//   shared_ptr inside SimTopology. SimTopology must not call any SimTransport
//   method after the owning SimNode has been destroyed.
//
// Delivery model:
//   send()      — queues bytes in the local outbound queue for peer_id.
//   flush_all() — drains ALL outbound queues, calling each peer's registered
//                 deliver_inbound() with this node's local_id as the sender.
//   inject_bytes() — directly calls deliver_inbound() for duplicate/test injection.
//                    Does NOT go through the outbound queue or drop/disconnect flags.
//
// Disconnect semantics:
//   set_connected(false): send() returns LinkDisconnected. Bytes already queued
//   are RETAINED and delivered when set_connected(true) is called again.
//
// Drop semantics:
//   set_drop_next(peer, true): the next send() to that peer silently discards the
//   bytes (returns OK, queues nothing). The flag resets to false automatically.
//
// Queue bounds (SIM_MAX_QUEUE_DEPTH):
//   Applied per directed link (A→B and B→A are independent).
//   Measured in packet count. Insertion beyond the limit returns QueueFull.

#include "relayx/transport/ITransport.hpp"
#include "relayx/common/DeviceId.hpp"

#include <queue>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include <cstddef>

namespace relayx {

// Maximum packets queued per directed link before QueueFull is returned.
// 64 * MAX_PACKET_SIZE(1280) = 81,920 bytes maximum per direction.
inline constexpr std::size_t SIM_MAX_QUEUE_DEPTH = 64;

class SimTransport final : public ITransport {
public:
    // local_id: the DeviceId of the node that owns this transport.
    explicit SimTransport(DeviceId local_id);

    ~SimTransport() override;

    // Not copyable or movable — owned exclusively by the parent SimNode.
    SimTransport(const SimTransport&) = delete;
    SimTransport& operator=(const SimTransport&) = delete;
    SimTransport(SimTransport&&) = delete;
    SimTransport& operator=(SimTransport&&) = delete;

    // ── ITransport ──────────────────────────────────────────────────────────

    void set_receive_callback(ReceiveCallback callback) override;

    [[nodiscard]] Result<void, TransportErrorCode>
        send(const DeviceId& peer_id, const std::vector<uint8_t>& bytes) override;

    [[nodiscard]] bool is_connected(const DeviceId& peer_id) const noexcept override;

    // ── SimTransport-specific link management (called by SimTopology) ────────

    // Register a bidirectional link entry from this node to peer_id.
    // remote — the SimTransport* of the peer (non-owning raw pointer).
    // Called once per direction by SimTopology::connect().
    void add_peer(const DeviceId& peer_id, SimTransport* remote);

    // Drain ALL outbound queues, delivering bytes to each peer's transport.
    // Called by SimTopology::step().
    void flush_all();

    // Drain outbound queue for a single peer only.
    void flush_peer(const DeviceId& peer_id);

    // Set link state. Queued bytes are retained across disconnect/reconnect.
    void set_connected(const DeviceId& peer_id, bool connected);

    // Silently discard the next send() to peer_id (simulates radio loss).
    // Returns to false automatically after one dropped packet.
    void set_drop_next(const DeviceId& peer_id, bool drop);

    // Test-only: directly call deliver_inbound() without going through the queue.
    // Used to inject duplicate bytes or synthesize inbound traffic.
    void inject_bytes(const DeviceId& from_peer_id, const std::vector<uint8_t>& bytes);

    // Called by remote SimTransport::flush_peer() to deliver bytes to this node.
    // from_id — identifies the sending peer to pass to this node's ReceiveCallback.
    void deliver_inbound(const DeviceId& from_id, const std::vector<uint8_t>& bytes);

private:
    struct OutboundLink {
        SimTransport* remote = nullptr;     // Non-owning pointer to peer's SimTransport
        bool connected = true;
        bool drop_next = false;
        std::queue<std::vector<uint8_t>> queue; // Bounded outbound queue
    };

    DeviceId local_id_;
    ReceiveCallback inbound_callback_;
    std::unordered_map<std::string, OutboundLink> links_; // keyed by DeviceId.value()
};

} // namespace relayx

#endif // RELAYX_SIMULATOR_SIM_TRANSPORT_HPP
