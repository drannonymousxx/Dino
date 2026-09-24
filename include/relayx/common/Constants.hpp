#ifndef RELAYX_COMMON_CONSTANTS_HPP
#define RELAYX_COMMON_CONSTANTS_HPP

#include <cstdint>
#include <cstddef>

namespace relayx {

// PROTO-008: Maximum emergency payload size (1 KB)
inline constexpr std::size_t MAX_PAYLOAD_SIZE = 1024;

// PROTO-009: Maximum total serialized packet size (1.25 KB - fits within standard MTU)
inline constexpr std::size_t MAX_PACKET_SIZE = 1280;

// Maximum allowed Device ID string length (bytes)
inline constexpr std::size_t MAX_DEVICE_ID_LENGTH = 64;

// PROTO-006: TTL limits (hops remaining)
inline constexpr uint32_t MAX_TTL = 64;
inline constexpr uint32_t DEFAULT_TTL = 16;
inline constexpr uint32_t MIN_TTL = 0;

// PROTO-007: Hop count maximum limit (prevents loop overflow)
inline constexpr uint32_t MAX_HOP_COUNT = 256;

// ===========================================================================
// Version 1 (Phase 1) fixed-field header layout:
//   Magic[4] + Version[1] + PacketType[1] + Priority[1] +
//   TTL[4] + HopCount[4] + CreatedAt[8] + ExpiresAt[8] +
//   DevIdLen[2] + PayloadLen[4]  = 37 bytes fixed header
// ===========================================================================
inline constexpr std::size_t FIXED_HEADER_SIZE_V1 = 37;

// Version 2 (Phase 2) fixed-field header layout (on top of V1):
//   V1 base[37] + PublicKey[32] + Nonce[24] + SigLen[2] + Sig[64] = 159 bytes
//   NOTE: In V2 the "payload" field in the frame is the AEAD ciphertext.
inline constexpr std::size_t FIXED_HEADER_SIZE_V2 = 159;

// Canonical Phase 1 header size alias (used by BinarySerializer and tests)
inline constexpr std::size_t FIXED_HEADER_SIZE = FIXED_HEADER_SIZE_V1;

// Magic bytes for network frame verification
// V1: "RLX1"  V2: "RLX2"
inline constexpr uint8_t MAGIC_BYTES_V1[4] = {'R', 'L', 'X', '1'};
inline constexpr uint8_t MAGIC_BYTES_V2[4] = {'R', 'L', 'X', '2'};

// Default magic bytes alias (resolves to V1 for backward compat serializer)
inline constexpr uint8_t MAGIC_BYTES[4] = {'R', 'L', 'X', '1'};

// Maximum stored packets limit in local DB
inline constexpr std::size_t MAX_STORED_PACKETS = 10000;

// Maximum stored replay hashes limit in local DB
inline constexpr std::size_t MAX_REPLAY_ENTRIES = 50000;

} // namespace relayx

#endif // RELAYX_COMMON_CONSTANTS_HPP

