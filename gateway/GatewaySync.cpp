// GatewaySync.cpp — Phase 6 gateway synchronization orchestrator.
// See GatewaySync.hpp for the full state transition contract.

#include "GatewaySync.hpp"
#include "IGatewayBackend.hpp"

#include "relayx/storage/IPacketStore.hpp"

namespace relayx {
namespace gateway {

GatewaySync::GatewaySync(IPacketStore& store, IGatewayBackend& backend)
    : store_(store), backend_(backend) {}

SyncStats GatewaySync::sync_once(uint64_t current_time) {
    return run_sync(/*pending_forward_only=*/false, current_time);
}

SyncStats GatewaySync::sync_retry_pending(uint64_t current_time) {
    return run_sync(/*pending_forward_only=*/true, current_time);
}

SyncStats GatewaySync::run_sync(bool pending_forward_only, uint64_t current_time) {
    SyncStats stats{};

    DeliveryState query_state = pending_forward_only
        ? DeliveryState::PENDING_FORWARD
        : DeliveryState::RECEIVED;

    auto records_res = store_.get_by_state(query_state);
    if (records_res.is_err()) return stats;

    for (const auto& rec : records_res.value()) {
        // Skip already-expired packets.
        if (rec.expires_at <= current_time) {
            ++stats.skipped;
            continue;
        }

        // Transition to PENDING_FORWARD (marks intent before network call).
        if (!pending_forward_only) {
            auto r = store_.set_state(rec.message_id, DeliveryState::PENDING_FORWARD);
            if (r.is_err()) {
                // Already delivered or invalid — skip.
                ++stats.skipped;
                continue;
            }
        }

        ++stats.submitted;

        SubmitRequest req;
        req.message_id = rec.message_id;
        req.blob       = rec.blob;

        SubmitResult result = backend_.submit(req);

        switch (result) {
            case SubmitResult::OK:
            case SubmitResult::Duplicate:
                // Both count as acknowledged — advance to DELIVERED.
                store_.set_state(rec.message_id, DeliveryState::DELIVERED);
                ++stats.acked;
                break;

            case SubmitResult::Rejected:
                // Malformed / policy violation — mark delivered to stop retrying.
                store_.set_state(rec.message_id, DeliveryState::DELIVERED);
                ++stats.rejected;
                break;

            case SubmitResult::Unavailable:
                // Transient failure — leave in PENDING_FORWARD for retry.
                ++stats.unavailable;
                break;
        }
    }

    return stats;
}

} // namespace gateway
} // namespace relayx
