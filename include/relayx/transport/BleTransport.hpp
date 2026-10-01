#ifndef RELAYX_TRANSPORT_BLE_TRANSPORT_HPP
#define RELAYX_TRANSPORT_BLE_TRANSPORT_HPP

// BleTransport.hpp — Phase 9 Real Device BLE/L2CAP Byte Transport.
//
// Implements ITransport for real-device Bluetooth LE / socket byte streams.
// Provides 4-byte length-prefixed framing, chunk reassembly, MTU bounds,
// and outbound queueing per peer link.

#include "relayx/transport/ITransport.hpp"

#include <mutex>
#include <map>
#include <vector>
#include <deque>
#include <cstdint>

namespace relayx {
namespace transport {

class BleTransport : public ITransport {
public:
    static constexpr std::size_t MAX_OUTBOUND_QUEUE = 64;

    BleTransport() = default;
    ~BleTransport() override = default;

    // ITransport interface.
    void set_receive_callback(ReceiveCallback callback) override;

    [[nodiscard]] Result<void, TransportErrorCode>
        send(const DeviceId& peer_id, const std::vector<uint8_t>& bytes) override;

    [[nodiscard]] bool is_connected(const DeviceId& peer_id) const noexcept override;

    // Real device peer lifecycle management.
    void register_peer(const DeviceId& peer_id, bool connected = true);
    void unregister_peer(const DeviceId& peer_id);
    void set_connected(const DeviceId& peer_id, bool connected);

    // Ingest raw byte chunk received from peer (e.g., via GATT / L2CAP).
    // Reassembles 4-byte length-prefixed frames and triggers ReceiveCallback.
    Result<void, TransportErrorCode>
        receive_chunk(const DeviceId& peer_id, const std::vector<uint8_t>& chunk);

    // Pull framed pending bytes ready for transmission to peer.
    std::vector<uint8_t> get_pending_outbound(const DeviceId& peer_id, std::size_t max_bytes);

    // Clear outbound queue for a peer.
    void clear_outbound(const DeviceId& peer_id);

private:
    struct PeerLink {
        bool connected = false;
        std::size_t frame_count = 0;
        std::deque<uint8_t> outbound_queue;
        std::vector<uint8_t> inbound_buffer;
    };

    mutable std::mutex mutex_;
    ReceiveCallback receive_callback_;
    std::map<std::string, PeerLink> peers_;
};

} // namespace transport
} // namespace relayx

#endif // RELAYX_TRANSPORT_BLE_TRANSPORT_HPP
