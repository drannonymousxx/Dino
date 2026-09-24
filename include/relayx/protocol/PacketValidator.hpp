#ifndef RELAYX_PROTOCOL_PACKET_VALIDATOR_HPP
#define RELAYX_PROTOCOL_PACKET_VALIDATOR_HPP

#include "relayx/packet/Packet.hpp"
#include "relayx/common/Result.hpp"

namespace relayx {

// PROTO-010: Structural & field-range packet validator
class PacketValidator {
public:
    // Performs structural, bounds, timestamp, and metadata validation on a Packet envelope
    [[nodiscard]] static Result<void> validate(const Packet& packet);
};

} // namespace relayx

#endif // RELAYX_PROTOCOL_PACKET_VALIDATOR_HPP
