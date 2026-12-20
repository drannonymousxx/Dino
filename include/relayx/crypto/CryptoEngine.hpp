#ifndef RELAYX_CRYPTO_CRYPTO_ENGINE_HPP
#define RELAYX_CRYPTO_CRYPTO_ENGINE_HPP

#include "relayx/crypto/PublicKey.hpp"
#include "relayx/crypto/PrivateKey.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/common/Result.hpp"

#include <vector>
#include <cstdint>
#include <cstddef>

namespace relayx {

// Domain separator for canonical Ed25519 signing
inline constexpr char SIGNATURE_DOMAIN_SEPARATOR[] = "RLX2_SIG";

// Nonce, Tag, Key, Signature sizes for XChaCha20-Poly1305 and Ed25519
inline constexpr std::size_t NONCE_SIZE = 24;
inline constexpr std::size_t AEAD_TAG_SIZE = 16;
inline constexpr std::size_t SYMMETRIC_KEY_SIZE = 32;
inline constexpr std::size_t SIGNATURE_SIZE = 64;

// SEC-007: Cryptographic engine for signatures and AEAD encryption
class CryptoEngine {
public:
    static Result<void> initialize();

    // Random symmetric key for standalone demonstrations and tests.
    static std::vector<uint8_t> generate_payload_key();

    // Derive an installation-specific payload key from its private identity.
    static std::vector<uint8_t> derive_payload_key(const PrivateKey& private_key);

    // Construct canonical signed byte sequence
    static std::vector<uint8_t> compute_signed_bytes(const Packet& packet);

    // Compute and attach Ed25519 signature to Packet
    static Result<void> sign_packet(Packet& packet, const PrivateKey& private_key);

    // Verify Ed25519 signature of Packet
    static Result<void> verify_signature(const Packet& packet, const PublicKey& public_key);

    // XChaCha20-Poly1305 AEAD payload encryption with AAD header binding
    static Result<std::vector<uint8_t>> encrypt_payload(
        const std::vector<uint8_t>& plaintext,
        const std::vector<uint8_t>& aad,
        const std::vector<uint8_t>& key,
        const uint8_t* nonce_24bytes
    );

    // XChaCha20-Poly1305 AEAD payload decryption
    static Result<std::vector<uint8_t>> decrypt_payload(
        const std::vector<uint8_t>& ciphertext,
        const std::vector<uint8_t>& aad,
        const std::vector<uint8_t>& key,
        const uint8_t* nonce_24bytes
    );

    // Generate 24-byte CSPRNG nonce
    static std::vector<uint8_t> generate_nonce();
};

} // namespace relayx

#endif // RELAYX_CRYPTO_CRYPTO_ENGINE_HPP
