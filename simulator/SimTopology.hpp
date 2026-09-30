#ifndef RELAYX_SIMULATOR_SIM_TOPOLOGY_HPP
#define RELAYX_SIMULATOR_SIM_TOPOLOGY_HPP

// SimTopology.hpp — Wires SimNodes together and drives deterministic step delivery.
//
// Ownership model:
//   SimTopology owns nodes via shared_ptr<SimNode>.
//   SimTopology holds non-owning raw SimTransport* pointers into each node's
//   transport for link management. These are valid for the lifetime of the node,
//   which equals the lifetime of SimTopology (since SimTopology holds the only
//   shared_ptrs).
//
// Topology configuration:
//   add_node()    — registers a node (takes ownership of the shared_ptr).
//   connect(A,B)  — establishes a bidirectional link A↔B via SimTransport::add_peer().
//
// Delivery:
//   step()        — flushes ALL outbound queues across ALL nodes.
//                   One call = one full delivery round (A→B for all connected pairs).
//
// Failure controls (delegated to SimTransport):
//   disconnect(A,B) — marks both directed A→B and B→A links as offline.
//                     Queued packets are retained and delivered on reconnect.
//   reconnect(A,B)  — marks both links as online again.
//   set_drop_next(A,B, true) — silently discards the next A→B packet.
//
// get_node() — retrieve a node by DeviceId for test assertions.

#include "SimTransport.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/transport/TransportError.hpp"
#include "relayx/common/Result.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace relayx {

// Forward declaration (SimNode.hpp is included in the .cpp).
class SimNode;

class SimTopology {
public:
    SimTopology() = default;

    // Not copyable or movable (holds raw non-owning transport pointers).
    SimTopology(const SimTopology&) = delete;
    SimTopology& operator=(const SimTopology&) = delete;
    SimTopology(SimTopology&&) = delete;
    SimTopology& operator=(SimTopology&&) = delete;

    ~SimTopology() = default;

    // Register a node with the topology. The topology takes a shared_ptr ownership.
    // Returns false if a node with the same DeviceId is already registered.
    bool add_node(std::shared_ptr<SimNode> node);

    // Establish a bidirectional link between two named nodes.
    // Returns PeerNotFound if either DeviceId is not registered.
    // Returns OK if the link is created (idempotent — re-connecting is safe).
    [[nodiscard]] Result<void, TransportErrorCode>
        connect(const DeviceId& a, const DeviceId& b);

    // Mark both directed A→B and B→A links as disconnected.
    // Queued bytes are retained and delivered when reconnect() is called.
    void disconnect(const DeviceId& a, const DeviceId& b);

    // Restore both directed A→B and B→A links to connected state.
    void reconnect(const DeviceId& a, const DeviceId& b);

    // Set the drop-next flag on the directed A→B link only.
    void set_drop_next(const DeviceId& from, const DeviceId& to, bool drop);

    // Flush all outbound queues across all nodes.
    // One call delivers all currently queued packets one hop forward.
    void step();

    // Phase 5: Automated forwarding + delivery in one call.
    // For each node: Router selects eligible RECEIVED packets and sends them to
    // all connected peers, then step() flushes the transport queues.
    // retry_pending — if true, also attempt to forward PENDING_FORWARD packets
    // that failed on a previous route_step() (e.g., due to a link outage).
    void route_step(bool retry_pending = false);

    // Retrieve a registered node by DeviceId (returns nullptr if not found).
    [[nodiscard]] std::shared_ptr<SimNode> get_node(const DeviceId& id) const;

    // Return the registered device IDs in insertion order.
    [[nodiscard]] const std::vector<DeviceId>& node_ids() const noexcept {
        return node_order_;
    }

private:
    std::unordered_map<std::string, std::shared_ptr<SimNode>> nodes_;
    std::unordered_map<std::string, SimTransport*>            transports_; // non-owning
    std::vector<DeviceId>                                     node_order_;
};

} // namespace relayx

#endif // RELAYX_SIMULATOR_SIM_TOPOLOGY_HPP
