#ifndef RELAYX_TRANSPORT_ITRANSPORT_HPP
#define RELAYX_TRANSPORT_ITRANSPORT_HPP

// ITransport.hpp — Phase 4 pure abstract transport interface.
//
// Design contract:
//   - ITransport is responsible only for raw byte delivery between named peers.
//   - It has NO knowledge of packet content, routing, cryptography or storage.
//   - Replacing SimTransport with BluetoothLeTransport requires implementing
//     this interface and injecting the new transport into SimNode::create().
//   - send() queues bytes (SimTransport) or initiates a write (future real transport).
//     Returning OK means bytes were accepted by the transport layer — NOT that the
//     remote node has received, validated or stored them.
//   - ReceiveCallback is invoked synchronously by SimTransport::flush_all().
//     Future async transports must document their callback thread context.
//   - Implementations must copy bytes before send() returns if they retain them
//     asynchronously; the caller's buffer may be freed after send() returns.

#include "relayx/transport/TransportError.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/common/Result.hpp"

#include <functional>
#include <vector>
#include <cstdint>

namespace relayx {

// SIM-FR-002: Callback invoked when raw bytes arrive from a peer.
// peer_id — identifies the sending peer.
// bytes   — raw serialized packet frame (Serializer::serialize() output).
using ReceiveCallback =
    std::function<void(const DeviceId& peer_id, const std::vector<uint8_t>& bytes)>;

// SIM-FR-001: Minimum transport interface for sending and receiving raw bytes.
class ITransport {
public:
    virtual ~ITransport() = default;

    // Register the callback invoked when inbound bytes arrive.
    // Must be called once before any bytes can be received.
    // A second call replaces the previous callback.
    virtual void set_receive_callback(ReceiveCallback callback) = 0;

    // Deliver raw serialized bytes to the named peer.
    // Returns PeerNotFound   — no link registered for peer_id.
    // Returns LinkDisconnected — link exists but peer is offline.
    // Returns QueueFull      — outbound queue capacity exhausted.
    // Returns OK             — bytes accepted by transport (NOT confirmed delivery).
    [[nodiscard]] virtual Result<void, TransportErrorCode>
        send(const DeviceId& peer_id, const std::vector<uint8_t>& bytes) = 0;

    // Returns true if a link to peer_id exists and is currently connected.
    // Returns false for unknown peers.
    [[nodiscard]] virtual bool is_connected(const DeviceId& peer_id) const noexcept = 0;
};

} // namespace relayx

#endif // RELAYX_TRANSPORT_ITRANSPORT_HPP
