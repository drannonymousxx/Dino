#ifndef RELAYX_GATEWAY_GATEWAY_SYNC_HPP
#define RELAYX_GATEWAY_GATEWAY_SYNC_HPP

// GatewaySync.hpp — Phase 6 gateway synchronization orchestrator.
//
// GatewaySync runs one synchronization round for a gateway node:
//   1. Query the local IPacketStore for all RECEIVED packets.
//   2. For each packet: transition to PENDING_FORWARD, submit to the backend.
//   3. On OK/Duplicate ack: transition to DELIVERED.
//   4. On Rejected: transition to DELIVERED (do not retry a bad packet).
//   5. On Unavailable: leave in PENDING_FORWARD (safe retry on next sync_once()).
//
// sync_retry_pending() follows the same flow but starts from PENDING_FORWARD.
//
// Thread safety: none — call from a single thread.

#include "IGatewayBackend.hpp"

#include <cstdint>

namespace relayx {

// Forward declaration — GatewaySync depends on IPacketStore, not SimNode.
class IPacketStore;

namespace gateway {

struct SyncStats {
    int submitted   = 0;  // Packets attempted.
    int acked       = 0;  // Accepted (OK or Duplicate).
    int rejected    = 0;  // Rejected by backend.
    int unavailable = 0;  // Transient failure — left in PENDING_FORWARD.
    int skipped     = 0;  // Expired or deserialize failure.
};

class GatewaySync {
public:
    explicit GatewaySync(IPacketStore& store, IGatewayBackend& backend);

    // Sync all RECEIVED packets. Returns aggregate statistics.
    SyncStats sync_once(uint64_t current_time);

    // Retry all PENDING_FORWARD packets (idempotent — backend deduplicates).
    SyncStats sync_retry_pending(uint64_t current_time);

private:
    SyncStats run_sync(bool pending_forward_only, uint64_t current_time);

    IPacketStore&    store_;
    IGatewayBackend& backend_;
};

} // namespace gateway
} // namespace relayx

#endif // RELAYX_GATEWAY_GATEWAY_SYNC_HPP
