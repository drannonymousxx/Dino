#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/crypto/CryptoEngine.hpp"

namespace relayx {

Result<void> PacketValidator::validate(const Packet& packet) {
    // PROTO-001: Protocol version must be supported
    if (!packet.protocol_version().is_supported()) {
        return Result<void>(PacketErrorCode::UnsupportedVersion,
            "Unsupported protocol version");
    }

    // PROTO-003: Packet type must not be UNKNOWN
    if (packet.packet_type() == PacketType::UNKNOWN) {
        return Result<void>(PacketErrorCode::InvalidPacketType,
            "Packet type cannot be UNKNOWN");
    }

    // PROTO-005: Priority must not be UNKNOWN
    if (packet.priority() == Priority::UNKNOWN) {
        return Result<void>(PacketErrorCode::InvalidPriority,
            "Priority cannot be UNKNOWN");
    }

    // PROTO-006: TTL bounds enforcement (0 <= TTL <= 64)
    if (packet.ttl() > MAX_TTL) {
        return Result<void>(PacketErrorCode::InvalidTtl,
            "TTL exceeds maximum allowed TTL limit (64)");
    }

    // PROTO-007: Hop count bounds enforcement (0 <= HopCount <= 256)
    if (packet.hop_count() > MAX_HOP_COUNT) {
        return Result<void>(PacketErrorCode::InvalidHopCount,
            "Hop count exceeds maximum hop count limit (256)");
    }

    // PROTO-004: Timestamp semantics (expires_at >= created_at)
    if (packet.expires_at() < packet.created_at()) {
        return Result<void>(PacketErrorCode::InvalidTimestamp,
            "expires_at timestamp must be >= created_at timestamp");
    }

    // Origin Device ID must be valid
    if (!packet.origin_device_id().is_valid()) {
        return Result<void>(PacketErrorCode::InvalidDeviceId,
            "Origin Device ID is invalid or empty");
    }

    // Version-specific validation
    if (packet.protocol_version().value() == 1) {
        // V1: plain payload size
        if (packet.payload().size() > MAX_PAYLOAD_SIZE) {
            return Result<void>(PacketErrorCode::PayloadTooLarge,
                "Payload size exceeds maximum limit (1024 bytes)");
        }
    } else if (packet.protocol_version().value() == 2) {
        // V2: requires valid Ed25519 public key
        if (!packet.public_key().is_valid()) {
            return Result<void>(PacketErrorCode::InvalidPublicKey,
                "Version 2 packet requires a valid 32-byte Ed25519 public key");
        }
        // V2: requires 24-byte XChaCha20 nonce
        if (packet.nonce().size() != NONCE_SIZE) {
            return Result<void>(PacketErrorCode::MalformedPacket,
                "Version 2 packet requires a 24-byte nonce");
        }
        // V2: signature must be absent or exactly 64 bytes
        if (!packet.signature().empty() &&
            packet.signature().size() != SIGNATURE_SIZE) {
            return Result<void>(PacketErrorCode::InvalidSignature,
                "Version 2 signature must be exactly 64 bytes if present");
        }
        // V2: ciphertext must include AEAD tag (>= 16 bytes if non-empty)
        // Maximum is plaintext_limit + tag
        if (packet.payload().size() > MAX_PAYLOAD_SIZE + AEAD_TAG_SIZE) {
            return Result<void>(PacketErrorCode::PayloadTooLarge,
                "Ciphertext size exceeds maximum limit");
        }
    }

    return Result<void>(true);
}

} // namespace relayx
