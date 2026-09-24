#ifndef RELAYX_PROTOCOL_SERIALIZER_HPP
#define RELAYX_PROTOCOL_SERIALIZER_HPP

#include "relayx/packet/Packet.hpp"
#include "relayx/common/Result.hpp"

#include <vector>
#include <cstdint>
#include <cstddef>

namespace relayx {

// PROTO-011: Versioned fixed-field binary serializer with length-prefixed variable fields
class Serializer {
public:
    // Serializes a Packet envelope into canonical network binary frame
    [[nodiscard]] static Result<std::vector<uint8_t>> serialize(const Packet& packet);

    // Deserializes a network binary frame into a Packet envelope with zero pre-allocation safety
    [[nodiscard]] static Result<Packet> deserialize(const std::vector<uint8_t>& bytes);
    [[nodiscard]] static Result<Packet> deserialize(const uint8_t* data, std::size_t size);
};

} // namespace relayx

#endif // RELAYX_PROTOCOL_SERIALIZER_HPP
