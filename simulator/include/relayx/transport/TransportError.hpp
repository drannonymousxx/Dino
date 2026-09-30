#ifndef RELAYX_TRANSPORT_TRANSPORT_ERROR_HPP
#define RELAYX_TRANSPORT_TRANSPORT_ERROR_HPP

#include <cstdint>
#include <string>

namespace relayx {

// SIM-FR-001: Transport-layer error domain — distinct from PacketErrorCode and StoreErrorCode.
// Transport errors describe delivery-level failures only; they have no knowledge of
// packet content, cryptography, routing or storage.
enum class TransportErrorCode : uint8_t {
    OK             = 0,
    PeerNotFound,       // No link registered for the named peer
    LinkDisconnected,   // Link exists but peer is currently marked offline
    QueueFull,          // Outbound queue for this peer has reached SIM_MAX_QUEUE_DEPTH
    SendFailed,         // Generic unrecoverable delivery failure
};

inline std::string to_string(TransportErrorCode code) {
    switch (code) {
        case TransportErrorCode::OK:              return "OK";
        case TransportErrorCode::PeerNotFound:    return "PeerNotFound";
        case TransportErrorCode::LinkDisconnected:return "LinkDisconnected";
        case TransportErrorCode::QueueFull:       return "QueueFull";
        case TransportErrorCode::SendFailed:      return "SendFailed";
        default:                                  return "Unknown";
    }
}

} // namespace relayx

#endif // RELAYX_TRANSPORT_TRANSPORT_ERROR_HPP
