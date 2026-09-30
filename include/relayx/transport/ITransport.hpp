#ifndef RELAYX_TRANSPORT_ITRANSPORT_HPP
#define RELAYX_TRANSPORT_ITRANSPORT_HPP

// ITransport.hpp — Pure abstract transport interface for raw byte frame delivery.
//
// Design contract:
//   - ITransport is responsible only for raw byte frame delivery between named peers.
//   - It has NO knowledge of packet content, routing, cryptography or storage.
//   - Replacing SimTransport with BleTransport requires implementing this interface.
//   - send() queues bytes (SimTransport) or initiates a write/chunking (BleTransport).
//     Returning OK means bytes were accepted by the transport layer — NOT that the
//     remote node has received, validated or stored them.
//   - ReceiveCallback is invoked synchronously or on transport thread when a complete
//     valid byte frame arrives.

#include "relayx/transport/TransportError.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/common/Result.hpp"

#include <functional>
#include <vector>
#include <cstdint>

namespace relayx {

// Callback invoked when raw bytes arrive from a peer.
// peer_id — identifies the sending peer.
// bytes   — raw serialized packet frame (Serializer::serialize() output).
using ReceiveCallback =
    std::function<void(const DeviceId& peer_id, const std::vector<uint8_t>& bytes)>;

class ITransport {
public:
    virtual ~ITransport() = default;

    // Register the callback invoked when inbound bytes arrive.
    virtual void set_receive_callback(ReceiveCallback callback) = 0;

    // Deliver raw serialized bytes to the named peer.
    [[nodiscard]] virtual Result<void, TransportErrorCode>
        send(const DeviceId& peer_id, const std::vector<uint8_t>& bytes) = 0;

    // Returns true if a link to peer_id exists and is currently connected.
    [[nodiscard]] virtual bool is_connected(const DeviceId& peer_id) const noexcept = 0;
};

} // namespace relayx

#endif // RELAYX_TRANSPORT_ITRANSPORT_HPP
