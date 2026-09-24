#include "relayx/packet/Packet.hpp"

namespace relayx {

Packet::Packet(ProtocolVersion version,
               PacketType packet_type,
               Priority priority,
               uint32_t ttl,
               uint32_t hop_count,
               uint64_t created_at,
               uint64_t expires_at,
               DeviceId origin_device_id,
               std::vector<uint8_t> payload)
    : version_(version),
      packet_type_(packet_type),
      priority_(priority),
      ttl_(ttl),
      hop_count_(hop_count),
      created_at_(created_at),
      expires_at_(expires_at),
      origin_device_id_(std::move(origin_device_id)),
      payload_(std::move(payload)) {}

Packet::Packet(ProtocolVersion version,
               PacketType packet_type,
               Priority priority,
               uint32_t ttl,
               uint32_t hop_count,
               uint64_t created_at,
               uint64_t expires_at,
               DeviceId origin_device_id,
               PublicKey public_key,
               std::vector<uint8_t> nonce,
               std::vector<uint8_t> payload,
               std::vector<uint8_t> signature)
    : version_(version),
      packet_type_(packet_type),
      priority_(priority),
      ttl_(ttl),
      hop_count_(hop_count),
      created_at_(created_at),
      expires_at_(expires_at),
      origin_device_id_(std::move(origin_device_id)),
      public_key_(std::move(public_key)),
      nonce_(std::move(nonce)),
      payload_(std::move(payload)),
      signature_(std::move(signature)) {}

Result<Packet> Packet::from_message(const Message& message,
                                    uint32_t ttl,
                                    uint32_t hop_count) {
    auto val = message.validate();
    if (val.is_err()) {
        return Result<Packet>(val.error(), val.error_message());
    }

    std::vector<uint8_t> serialized_msg = message.serialize();

    // V1 packet: plain (unencrypted) protocol envelope for Phase 1 compatibility
    Packet pkt(ProtocolVersion(1),
               PacketType::MESSAGE,
               message.priority(),
               ttl,
               hop_count,
               message.created_at(),
               message.expires_at(),
               message.origin_device_id(),
               std::move(serialized_msg));

    return Result<Packet>(std::move(pkt));
}

} // namespace relayx
