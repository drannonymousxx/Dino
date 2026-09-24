#include "relayx/protocol/Serializer.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/PublicKey.hpp"

namespace relayx {

// ===========================================================================
// Version 1 Serialization
// Wire layout (big-endian):
//   Magic[4] | Version[1] | PacketType[1] | Priority[1] |
//   TTL[4] | HopCount[4] | CreatedAt[8] | ExpiresAt[8] |
//   DevIdLen[2] | DevId[DevIdLen] | PayloadLen[4] | Payload[PayloadLen]
// ===========================================================================

static Result<std::vector<uint8_t>> serialize_v1(const Packet& packet) {
    const std::string& dev_id_str = packet.origin_device_id().to_string();
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id_str.length());
    uint32_t payload_len = static_cast<uint32_t>(packet.payload().size());

    // Fixed header is 37 bytes (before variable-length fields)
    std::size_t total_size = FIXED_HEADER_SIZE_V1 + dev_id_len + payload_len;
    if (total_size > MAX_PACKET_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::PacketTooLarge,
            "Serialized packet exceeds maximum packet size limit (1280 bytes)");
    }

    std::vector<uint8_t> buf;
    buf.reserve(total_size);

    // 1. Magic Header (4 bytes) — "RLX1"
    buf.push_back(MAGIC_BYTES_V1[0]);
    buf.push_back(MAGIC_BYTES_V1[1]);
    buf.push_back(MAGIC_BYTES_V1[2]);
    buf.push_back(MAGIC_BYTES_V1[3]);

    // 2. Protocol Version (1 byte)
    buf.push_back(packet.protocol_version().value());

    // 3. Packet Type (1 byte)
    buf.push_back(static_cast<uint8_t>(packet.packet_type()));

    // 4. Priority (1 byte)
    buf.push_back(static_cast<uint8_t>(packet.priority()));

    // 5. TTL (4 bytes big-endian)
    uint32_t ttl = packet.ttl();
    buf.push_back(static_cast<uint8_t>((ttl >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ttl >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ttl >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(ttl & 0xFF));

    // 6. Hop Count (4 bytes big-endian)
    uint32_t hop = packet.hop_count();
    buf.push_back(static_cast<uint8_t>((hop >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((hop >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((hop >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(hop & 0xFF));

    // 7. Created At (8 bytes big-endian)
    uint64_t created = packet.created_at();
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((created >> (i * 8)) & 0xFF));
    }

    // 8. Expires At (8 bytes big-endian)
    uint64_t expires = packet.expires_at();
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((expires >> (i * 8)) & 0xFF));
    }

    // 9. Device ID Length (2 bytes big-endian) + String bytes
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    buf.insert(buf.end(), dev_id_str.begin(), dev_id_str.end());

    // 10. Payload Length (4 bytes big-endian) + Raw payload bytes
    buf.push_back(static_cast<uint8_t>((payload_len >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((payload_len >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((payload_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(payload_len & 0xFF));
    buf.insert(buf.end(), packet.payload().begin(), packet.payload().end());

    return Result<std::vector<uint8_t>>(std::move(buf));
}

// ===========================================================================
// Version 2 Serialization
// Wire layout (big-endian):
//   Magic[4] | Version[1] | PacketType[1] | Priority[1] |
//   TTL[4] | HopCount[4] | CreatedAt[8] | ExpiresAt[8] |
//   DevIdLen[2] | DevId[DevIdLen] |
//   PublicKey[32] | Nonce[24] |
//   CiphertextLen[4] | Ciphertext[CiphertextLen] |
//   SigLen[2] | Signature[SigLen]
// NOTE: PrivateKey is NEVER serialized.
// ===========================================================================

static Result<std::vector<uint8_t>> serialize_v2(const Packet& packet) {
    const std::string& dev_id_str = packet.origin_device_id().to_string();
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id_str.length());
    uint32_t ciphertext_len = static_cast<uint32_t>(packet.payload().size());
    uint16_t sig_len = static_cast<uint16_t>(packet.signature().size());

    // Must have valid public key and nonce for V2
    if (!packet.public_key().is_valid()) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::InvalidPublicKey,
            "V2 packet requires a valid Ed25519 public key");
    }
    if (packet.nonce().size() != NONCE_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::MalformedPacket,
            "V2 packet requires a 24-byte nonce");
    }

    std::size_t total_size =
        4 + 1 + 1 + 1 + 4 + 4 + 8 + 8 +   // fixed prefix (same as V1)
        2 + dev_id_len +                    // DevIdLen + DevId
        PublicKey::KEY_SIZE +               // PublicKey (32 bytes)
        NONCE_SIZE +                        // Nonce (24 bytes)
        4 + ciphertext_len +               // CiphertextLen + Ciphertext
        2 + sig_len;                        // SigLen + Signature

    if (total_size > MAX_PACKET_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::PacketTooLarge,
            "Serialized V2 packet exceeds maximum packet size limit");
    }

    std::vector<uint8_t> buf;
    buf.reserve(total_size);

    // 1. Magic Header (4 bytes) — "RLX2"
    buf.push_back(MAGIC_BYTES_V2[0]);
    buf.push_back(MAGIC_BYTES_V2[1]);
    buf.push_back(MAGIC_BYTES_V2[2]);
    buf.push_back(MAGIC_BYTES_V2[3]);

    // 2. Protocol Version (1 byte) = 2
    buf.push_back(packet.protocol_version().value());

    // 3. Packet Type (1 byte)
    buf.push_back(static_cast<uint8_t>(packet.packet_type()));

    // 4. Priority (1 byte)
    buf.push_back(static_cast<uint8_t>(packet.priority()));

    // 5. TTL (4 bytes big-endian)
    uint32_t ttl = packet.ttl();
    buf.push_back(static_cast<uint8_t>((ttl >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ttl >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ttl >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(ttl & 0xFF));

    // 6. Hop Count (4 bytes big-endian)
    uint32_t hop = packet.hop_count();
    buf.push_back(static_cast<uint8_t>((hop >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((hop >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((hop >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(hop & 0xFF));

    // 7. Created At (8 bytes big-endian)
    uint64_t created = packet.created_at();
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((created >> (i * 8)) & 0xFF));
    }

    // 8. Expires At (8 bytes big-endian)
    uint64_t expires = packet.expires_at();
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((expires >> (i * 8)) & 0xFF));
    }

    // 9. Device ID Length (2 bytes big-endian) + String bytes
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    buf.insert(buf.end(), dev_id_str.begin(), dev_id_str.end());

    // 10. Public Key (32 bytes, fixed-length Ed25519)
    buf.insert(buf.end(), packet.public_key().bytes().begin(), packet.public_key().bytes().end());

    // 11. Nonce (24 bytes, fixed-length XChaCha20)
    const auto& nonce = packet.nonce();
    buf.insert(buf.end(), nonce.begin(), nonce.end());

    // 12. Ciphertext Length (4 bytes big-endian) + Ciphertext bytes
    buf.push_back(static_cast<uint8_t>((ciphertext_len >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ciphertext_len >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ciphertext_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(ciphertext_len & 0xFF));
    buf.insert(buf.end(), packet.payload().begin(), packet.payload().end());

    // 13. Signature Length (2 bytes big-endian) + Signature bytes
    buf.push_back(static_cast<uint8_t>((sig_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(sig_len & 0xFF));
    buf.insert(buf.end(), packet.signature().begin(), packet.signature().end());

    return Result<std::vector<uint8_t>>(std::move(buf));
}

// ===========================================================================
// Public API
// ===========================================================================

Result<std::vector<uint8_t>> Serializer::serialize(const Packet& packet) {
    auto val = PacketValidator::validate(packet);
    if (val.is_err()) {
        return Result<std::vector<uint8_t>>(val.error(), val.error_message());
    }

    if (packet.protocol_version().value() == 1) {
        return serialize_v1(packet);
    } else if (packet.protocol_version().value() == 2) {
        return serialize_v2(packet);
    }

    return Result<std::vector<uint8_t>>(PacketErrorCode::UnsupportedVersion,
        "Cannot serialize: unsupported protocol version");
}

Result<Packet> Serializer::deserialize(const std::vector<uint8_t>& bytes) {
    return deserialize(bytes.data(), bytes.size());
}

Result<Packet> Serializer::deserialize(const uint8_t* data, std::size_t size) {
    // Minimum check: at least 4 magic bytes so we can dispatch on version
    if (data == nullptr || size < 4) {
        return Result<Packet>(PacketErrorCode::TruncatedData,
            "Packet buffer too small for magic header");
    }

    // Dispatch on magic bytes → version
    bool is_v1 = (data[0] == MAGIC_BYTES_V1[0] && data[1] == MAGIC_BYTES_V1[1] &&
                  data[2] == MAGIC_BYTES_V1[2] && data[3] == MAGIC_BYTES_V1[3]);
    bool is_v2 = (data[0] == MAGIC_BYTES_V2[0] && data[1] == MAGIC_BYTES_V2[1] &&
                  data[2] == MAGIC_BYTES_V2[2] && data[3] == MAGIC_BYTES_V2[3]);

    if (!is_v1 && !is_v2) {
        return Result<Packet>(PacketErrorCode::MalformedHeader,
            "Invalid magic bytes in packet header");
    }

    // Now require minimum fixed header
    if (size < FIXED_HEADER_SIZE_V1) {
        return Result<Packet>(PacketErrorCode::TruncatedData,
            "Packet buffer too small for fixed header");
    }

    std::size_t offset = 4; // past magic

    // Protocol Version
    uint8_t ver_val = data[offset++];
    ProtocolVersion version(ver_val);
    if (!version.is_supported()) {
        return Result<Packet>(PacketErrorCode::UnsupportedVersion,
            "Unsupported protocol version");
    }

    // Validate magic matches version
    if (ver_val == 1 && !is_v1) {
        return Result<Packet>(PacketErrorCode::MalformedHeader,
            "Magic bytes mismatch: expected RLX1 for version 1");
    }
    if (ver_val == 2 && !is_v2) {
        return Result<Packet>(PacketErrorCode::MalformedHeader,
            "Magic bytes mismatch: expected RLX2 for version 2");
    }

    // Packet Type
    uint8_t pkt_type_val = data[offset++];
    PacketType packet_type = static_cast<PacketType>(pkt_type_val);
    if (packet_type == PacketType::UNKNOWN ||
        pkt_type_val > static_cast<uint8_t>(PacketType::SYNC_ACK)) {
        return Result<Packet>(PacketErrorCode::InvalidPacketType,
            "Invalid packet type in header");
    }

    // Priority
    uint8_t priority_val = data[offset++];
    Priority priority = static_cast<Priority>(priority_val);
    if (priority == Priority::UNKNOWN ||
        priority_val > static_cast<uint8_t>(Priority::LOW)) {
        return Result<Packet>(PacketErrorCode::InvalidPriority,
            "Invalid priority level in header");
    }

    // TTL (4 bytes BE)
    uint32_t ttl = (static_cast<uint32_t>(data[offset])     << 24) |
                   (static_cast<uint32_t>(data[offset + 1]) << 16) |
                   (static_cast<uint32_t>(data[offset + 2]) <<  8) |
                    static_cast<uint32_t>(data[offset + 3]);
    offset += 4;
    if (ttl > MAX_TTL) {
        return Result<Packet>(PacketErrorCode::InvalidTtl,
            "TTL value exceeds maximum limit");
    }

    // Hop Count (4 bytes BE)
    uint32_t hop_count = (static_cast<uint32_t>(data[offset])     << 24) |
                         (static_cast<uint32_t>(data[offset + 1]) << 16) |
                         (static_cast<uint32_t>(data[offset + 2]) <<  8) |
                          static_cast<uint32_t>(data[offset + 3]);
    offset += 4;
    if (hop_count > MAX_HOP_COUNT) {
        return Result<Packet>(PacketErrorCode::InvalidHopCount,
            "Hop count value exceeds maximum limit");
    }

    // Created At (8 bytes BE)
    uint64_t created_at = 0;
    for (int i = 0; i < 8; ++i) {
        created_at = (created_at << 8) | static_cast<uint64_t>(data[offset++]);
    }

    // Expires At (8 bytes BE)
    uint64_t expires_at = 0;
    for (int i = 0; i < 8; ++i) {
        expires_at = (expires_at << 8) | static_cast<uint64_t>(data[offset++]);
    }

    if (expires_at < created_at) {
        return Result<Packet>(PacketErrorCode::InvalidTimestamp,
            "expires_at timestamp precedes created_at");
    }

    // Device ID Length & Value
    if (offset + 2 > size) {
        return Result<Packet>(PacketErrorCode::TruncatedData,
            "Truncated buffer before device ID length");
    }
    uint16_t dev_id_len = (static_cast<uint16_t>(data[offset]) << 8) |
                           static_cast<uint16_t>(data[offset + 1]);
    offset += 2;

    if (dev_id_len == 0 || dev_id_len > MAX_DEVICE_ID_LENGTH) {
        return Result<Packet>(PacketErrorCode::InvalidDeviceId,
            "Device ID length invalid");
    }
    if (offset + dev_id_len > size) {
        return Result<Packet>(PacketErrorCode::TruncatedData,
            "Truncated buffer before device ID data");
    }
    std::string dev_id_str(reinterpret_cast<const char*>(data + offset), dev_id_len);
    offset += dev_id_len;

    DeviceId origin_device_id(dev_id_str);
    if (!origin_device_id.is_valid()) {
        return Result<Packet>(PacketErrorCode::InvalidDeviceId,
            "Invalid device ID string encoding");
    }

    // -----------------------------------------------------------------------
    // Version 1: payload only
    // -----------------------------------------------------------------------
    if (ver_val == 1) {
        if (offset + 4 > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Truncated buffer before payload length");
        }
        uint32_t payload_len = (static_cast<uint32_t>(data[offset])     << 24) |
                               (static_cast<uint32_t>(data[offset + 1]) << 16) |
                               (static_cast<uint32_t>(data[offset + 2]) <<  8) |
                                static_cast<uint32_t>(data[offset + 3]);
        offset += 4;

        if (payload_len > MAX_PAYLOAD_SIZE) {
            return Result<Packet>(PacketErrorCode::PayloadTooLarge,
                "Payload length field exceeds limit (1024 bytes)");
        }
        if (offset + payload_len > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Buffer ended before full payload arrived");
        }
        if (size > offset + payload_len) {
            return Result<Packet>(PacketErrorCode::TrailingGarbage,
                "Trailing unparsed bytes present after end of packet");
        }

        // Safe pre-allocation after all bounds checks pass
        std::vector<uint8_t> payload(data + offset, data + offset + payload_len);

        Packet packet(version, packet_type, priority, ttl, hop_count,
                      created_at, expires_at,
                      std::move(origin_device_id),
                      std::move(payload));

        auto val = PacketValidator::validate(packet);
        if (val.is_err()) {
            return Result<Packet>(val.error(), val.error_message());
        }
        return Result<Packet>(std::move(packet));
    }

    // -----------------------------------------------------------------------
    // Version 2: PublicKey + Nonce + Ciphertext + Signature
    // -----------------------------------------------------------------------
    if (ver_val == 2) {
        // Public Key (32 bytes, fixed)
        if (offset + PublicKey::KEY_SIZE > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Truncated buffer before public key");
        }
        PublicKey public_key(data + offset, PublicKey::KEY_SIZE);
        offset += PublicKey::KEY_SIZE;
        if (!public_key.is_valid()) {
            return Result<Packet>(PacketErrorCode::InvalidPublicKey,
                "Invalid or zero-length public key in V2 packet");
        }

        // Nonce (24 bytes, fixed)
        if (offset + NONCE_SIZE > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Truncated buffer before nonce");
        }
        std::vector<uint8_t> nonce(data + offset, data + offset + NONCE_SIZE);
        offset += NONCE_SIZE;

        // Ciphertext Length (4 bytes BE) + Ciphertext
        if (offset + 4 > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Truncated buffer before ciphertext length");
        }
        uint32_t ciphertext_len = (static_cast<uint32_t>(data[offset])     << 24) |
                                  (static_cast<uint32_t>(data[offset + 1]) << 16) |
                                  (static_cast<uint32_t>(data[offset + 2]) <<  8) |
                                   static_cast<uint32_t>(data[offset + 3]);
        offset += 4;

        if (ciphertext_len > MAX_PAYLOAD_SIZE + AEAD_TAG_SIZE) {
            return Result<Packet>(PacketErrorCode::PayloadTooLarge,
                "Ciphertext length exceeds maximum limit");
        }
        if (offset + ciphertext_len > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Buffer ended before full ciphertext arrived");
        }
        std::vector<uint8_t> ciphertext(data + offset, data + offset + ciphertext_len);
        offset += ciphertext_len;

        // Signature Length (2 bytes BE) + Signature
        if (offset + 2 > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Truncated buffer before signature length");
        }
        uint16_t sig_len = (static_cast<uint16_t>(data[offset]) << 8) |
                            static_cast<uint16_t>(data[offset + 1]);
        offset += 2;

        if (sig_len != 0 && sig_len != SIGNATURE_SIZE) {
            return Result<Packet>(PacketErrorCode::InvalidSignature,
                "V2 signature must be 0 or 64 bytes");
        }
        if (offset + sig_len > size) {
            return Result<Packet>(PacketErrorCode::TruncatedData,
                "Truncated buffer before signature data");
        }
        std::vector<uint8_t> signature(data + offset, data + offset + sig_len);
        offset += sig_len;

        if (size > offset) {
            return Result<Packet>(PacketErrorCode::TrailingGarbage,
                "Trailing unparsed bytes present after end of V2 packet");
        }

        Packet packet(version, packet_type, priority, ttl, hop_count,
                      created_at, expires_at,
                      std::move(origin_device_id),
                      std::move(public_key),
                      std::move(nonce),
                      std::move(ciphertext),
                      std::move(signature));

        auto val = PacketValidator::validate(packet);
        if (val.is_err()) {
            return Result<Packet>(val.error(), val.error_message());
        }
        return Result<Packet>(std::move(packet));
    }

    return Result<Packet>(PacketErrorCode::UnsupportedVersion,
        "Cannot deserialize: unhandled protocol version");
}

} // namespace relayx
