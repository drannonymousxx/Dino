#ifndef RELAYX_PACKET_PACKET_HPP
#define RELAYX_PACKET_PACKET_HPP

#include "relayx/common/Types.hpp"
#include "relayx/common/ProtocolVersion.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/common/Result.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/crypto/PublicKey.hpp"
#include "relayx/packet/Message.hpp"

#include <vector>
#include <cstdint>

namespace relayx {

// PROTO-003: Network protocol envelope model (Version 1 & Version 2)
class Packet {
public:
    Packet() = default;
    Packet(ProtocolVersion version,
           PacketType packet_type,
           Priority priority,
           uint32_t ttl,
           uint32_t hop_count,
           uint64_t created_at,
           uint64_t expires_at,
           DeviceId origin_device_id,
           std::vector<uint8_t> payload);

    Packet(ProtocolVersion version,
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
           std::vector<uint8_t> signature = {});

    // Helper factory to wrap a logical Message into a MESSAGE packet envelope
    static Result<Packet> from_message(const Message& message,
                                       uint32_t ttl = DEFAULT_TTL,
                                       uint32_t hop_count = 0);

    [[nodiscard]] const ProtocolVersion& protocol_version() const noexcept { return version_; }
    [[nodiscard]] PacketType packet_type() const noexcept { return packet_type_; }
    [[nodiscard]] Priority priority() const noexcept { return priority_; }
    [[nodiscard]] uint32_t ttl() const noexcept { return ttl_; }
    [[nodiscard]] uint32_t hop_count() const noexcept { return hop_count_; }
    [[nodiscard]] uint64_t created_at() const noexcept { return created_at_; }
    [[nodiscard]] uint64_t expires_at() const noexcept { return expires_at_; }
    [[nodiscard]] const DeviceId& origin_device_id() const noexcept { return origin_device_id_; }
    [[nodiscard]] const PublicKey& public_key() const noexcept { return public_key_; }
    [[nodiscard]] const std::vector<uint8_t>& nonce() const noexcept { return nonce_; }
    [[nodiscard]] const std::vector<uint8_t>& payload() const noexcept { return payload_; }
    [[nodiscard]] const std::vector<uint8_t>& signature() const noexcept { return signature_; }

    void set_ttl(uint32_t ttl) noexcept { ttl_ = ttl; }
    void set_hop_count(uint32_t hop_count) noexcept { hop_count_ = hop_count; }
    void set_public_key(PublicKey public_key) noexcept { public_key_ = std::move(public_key); }
    void set_nonce(std::vector<uint8_t> nonce) noexcept { nonce_ = std::move(nonce); }
    void set_payload(std::vector<uint8_t> payload) noexcept { payload_ = std::move(payload); }
    void set_signature(std::vector<uint8_t> signature) noexcept { signature_ = std::move(signature); }

private:
    ProtocolVersion version_{1}; // Default V1 — use explicit constructor for V2
    PacketType packet_type_{PacketType::UNKNOWN};
    Priority priority_{Priority::UNKNOWN};
    uint32_t ttl_{DEFAULT_TTL};
    uint32_t hop_count_{0};
    uint64_t created_at_{0};
    uint64_t expires_at_{0};
    DeviceId origin_device_id_;
    PublicKey public_key_;
    std::vector<uint8_t> nonce_;
    std::vector<uint8_t> payload_;
    std::vector<uint8_t> signature_;
};

} // namespace relayx

#endif // RELAYX_PACKET_PACKET_HPP
