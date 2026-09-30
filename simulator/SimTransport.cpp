// SimTransport.cpp — In-process queue-backed transport implementation.
// See SimTransport.hpp for the full ownership and delivery contract.

#include "SimTransport.hpp"

namespace relayx {

SimTransport::SimTransport(DeviceId local_id)
    : local_id_(std::move(local_id)) {}

SimTransport::~SimTransport() {
    // Clear callback first so no stale captures can fire after destruction.
    inbound_callback_ = nullptr;
}

void SimTransport::set_receive_callback(ReceiveCallback callback) {
    inbound_callback_ = std::move(callback);
}

Result<void, TransportErrorCode>
SimTransport::send(const DeviceId& peer_id, const std::vector<uint8_t>& bytes) {
    auto it = links_.find(peer_id.value());
    if (it == links_.end()) {
        return Result<void, TransportErrorCode>(TransportErrorCode::PeerNotFound);
    }

    OutboundLink& link = it->second;

    if (!link.connected) {
        return Result<void, TransportErrorCode>(TransportErrorCode::LinkDisconnected);
    }

    // Silent drop: consume the flag and return OK without queuing.
    if (link.drop_next) {
        link.drop_next = false;
        return Result<void, TransportErrorCode>();
    }

    if (link.queue.size() >= SIM_MAX_QUEUE_DEPTH) {
        return Result<void, TransportErrorCode>(TransportErrorCode::QueueFull);
    }

    link.queue.push(bytes);
    return Result<void, TransportErrorCode>();
}

bool SimTransport::is_connected(const DeviceId& peer_id) const noexcept {
    auto it = links_.find(peer_id.value());
    if (it == links_.end()) return false;
    return it->second.connected;
}

void SimTransport::add_peer(const DeviceId& peer_id, SimTransport* remote) {
    OutboundLink& link = links_[peer_id.value()];
    link.remote = remote;
    // Preserve existing queue/connected/drop_next state if re-adding.
}

void SimTransport::flush_all() {
    for (auto& [peer_key, link] : links_) {
        if (!link.remote) continue;
        while (!link.queue.empty()) {
            auto bytes = std::move(link.queue.front());
            link.queue.pop();
            link.remote->deliver_inbound(local_id_, bytes);
        }
    }
}

void SimTransport::flush_peer(const DeviceId& peer_id) {
    auto it = links_.find(peer_id.value());
    if (it == links_.end() || !it->second.remote) return;

    OutboundLink& link = it->second;
    while (!link.queue.empty()) {
        auto bytes = std::move(link.queue.front());
        link.queue.pop();
        link.remote->deliver_inbound(local_id_, bytes);
    }
}

void SimTransport::set_connected(const DeviceId& peer_id, bool connected) {
    auto it = links_.find(peer_id.value());
    if (it != links_.end()) {
        it->second.connected = connected;
    }
}

void SimTransport::set_drop_next(const DeviceId& peer_id, bool drop) {
    auto it = links_.find(peer_id.value());
    if (it != links_.end()) {
        it->second.drop_next = drop;
    }
}

void SimTransport::inject_bytes(const DeviceId& from_peer_id,
                                const std::vector<uint8_t>& bytes) {
    deliver_inbound(from_peer_id, bytes);
}

void SimTransport::deliver_inbound(const DeviceId& from_id,
                                   const std::vector<uint8_t>& bytes) {
    if (inbound_callback_) {
        inbound_callback_(from_id, bytes);
    }
}

} // namespace relayx
