#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/common/Constants.hpp"
#include <cstring>
#include <algorithm>

#ifdef HAVE_LIBSODIUM
#include <sodium.h>
#endif

namespace relayx {

Result<void> CryptoEngine::initialize() {
#ifdef HAVE_LIBSODIUM
    if (sodium_init() < 0) {
        return Result<void>(PacketErrorCode::MalformedPacket,
            "libsodium initialization failed");
    }
#endif
    return Result<void>(true);
}

std::vector<uint8_t> CryptoEngine::generate_payload_key() {
    std::vector<uint8_t> key(SYMMETRIC_KEY_SIZE);
#ifdef HAVE_LIBSODIUM
    randombytes_buf(key.data(), key.size());
#else
    // Explicit test-only build; real encryption is unavailable.
    auto nonce = generate_nonce();
    std::copy(nonce.begin(), nonce.end(), key.begin());
#endif
    return key;
}

std::vector<uint8_t> CryptoEngine::derive_payload_key(const PrivateKey& private_key) {
    if (!private_key.is_valid()) return {};
#ifdef HAVE_LIBSODIUM
    static constexpr char context[] = "relayx/local-payload/v1";
    std::vector<uint8_t> key(SYMMETRIC_KEY_SIZE);
    if (crypto_generichash(key.data(), key.size(),
            reinterpret_cast<const unsigned char*>(context), sizeof(context) - 1,
            private_key.data(), private_key.size()) != 0) return {};
    return key;
#else
    return {};
#endif
}

std::vector<uint8_t> CryptoEngine::generate_nonce() {
    std::vector<uint8_t> nonce(NONCE_SIZE, 0);
#ifdef HAVE_LIBSODIUM
    randombytes_buf(nonce.data(), NONCE_SIZE);
#else
#ifndef RELAYX_ALLOW_STUB_CRYPTO
#error "Building without libsodium produces insecure binaries. Define RELAYX_ALLOW_STUB_CRYPTO to override."
#endif
    // Fallback: deterministic counter (NOT suitable for production use)
    static uint8_t counter = 1;
    for (std::size_t i = 0; i < NONCE_SIZE; ++i) {
        nonce[i] = counter++;
    }
#endif
    return nonce;
}

// ---------------------------------------------------------------------------
// Canonical signed-byte construction for Ed25519
// Field order is deterministic and documented:
//   DOMAIN_SEP\0 | Version[1] | PacketType[1] | Priority[1] |
//   CreatedAt[8BE] | ExpiresAt[8BE] |
//   DevIdLen[2BE] | DevId[DevIdLen] |
//   Nonce[24] |
//   CiphertextLen[4BE] | Ciphertext[CiphertextLen]
//
// NOTE: TTL and HopCount are intentionally EXCLUDED because they are
// mutable forwarding fields that change at each relay hop. Authenticating
// them end-to-end would break forwarding. The end-to-end authenticated
// fields are the immutable ones above.
// ---------------------------------------------------------------------------
std::vector<uint8_t> CryptoEngine::compute_signed_bytes(const Packet& packet) {
    std::vector<uint8_t> buf;

    // 1. Domain Separator ("RLX2_SIG\0") — prevents cross-protocol attacks
    for (char c : SIGNATURE_DOMAIN_SEPARATOR) {
        buf.push_back(static_cast<uint8_t>(c));
    }
    buf.push_back(0x00); // explicit null terminator for separator

    // 2. Protocol Version (1 byte)
    buf.push_back(packet.protocol_version().value());

    // 3. Packet Type (1 byte)
    buf.push_back(static_cast<uint8_t>(packet.packet_type()));

    // 4. Priority (1 byte) — immutable application priority
    buf.push_back(static_cast<uint8_t>(packet.priority()));

    // 5. Created At (8 bytes big-endian) — immutable origin timestamp
    uint64_t created = packet.created_at();
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((created >> (i * 8)) & 0xFF));
    }

    // 6. Expires At (8 bytes big-endian) — immutable expiry
    uint64_t expires = packet.expires_at();
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((expires >> (i * 8)) & 0xFF));
    }

    // 7. Device ID Length (2 bytes BE) + Device ID bytes — immutable origin
    const std::string& dev_id_str = packet.origin_device_id().to_string();
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id_str.length());
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    buf.insert(buf.end(), dev_id_str.begin(), dev_id_str.end());

    // 8. Nonce (24 bytes) — immutable per-packet random value
    const auto& nonce = packet.nonce();
    if (nonce.size() == NONCE_SIZE) {
        buf.insert(buf.end(), nonce.begin(), nonce.end());
    } else {
        // Pad with zeros if nonce missing (will fail signature verification)
        buf.insert(buf.end(), NONCE_SIZE, 0x00);
    }

    // 9. Ciphertext Length (4 bytes BE) + Ciphertext — payload authenticated
    const auto& ciphertext = packet.payload();
    uint32_t ciph_len = static_cast<uint32_t>(ciphertext.size());
    buf.push_back(static_cast<uint8_t>((ciph_len >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ciph_len >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((ciph_len >>  8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(ciph_len & 0xFF));
    buf.insert(buf.end(), ciphertext.begin(), ciphertext.end());

    return buf;
}

Result<void> CryptoEngine::sign_packet(Packet& packet, const PrivateKey& private_key) {
    if (!private_key.is_valid()) {
        return Result<void>(PacketErrorCode::InvalidPrivateKey,
            "Invalid private key for signing");
    }

    std::vector<uint8_t> signed_bytes = compute_signed_bytes(packet);
    std::vector<uint8_t> signature(SIGNATURE_SIZE, 0);

#ifdef HAVE_LIBSODIUM
    unsigned long long sig_len = 0;
    if (crypto_sign_detached(
            signature.data(), &sig_len,
            signed_bytes.data(), signed_bytes.size(),
            private_key.data()) != 0) {
        return Result<void>(PacketErrorCode::InvalidSignature,
            "Ed25519 signature generation failed");
    }
    // sig_len must always equal SIGNATURE_SIZE for Ed25519
    if (sig_len != SIGNATURE_SIZE) {
        return Result<void>(PacketErrorCode::InvalidSignature,
            "Unexpected Ed25519 signature length");
    }
#else
#ifndef RELAYX_ALLOW_STUB_CRYPTO
#error "Building without libsodium produces insecure binaries. Define RELAYX_ALLOW_STUB_CRYPTO to override."
#endif
    // Development stub: fill with recognizable sentinel (not secure)
    std::fill(signature.begin(), signature.end(), 0xAA);
#endif

    packet.set_signature(signature);
    return Result<void>(true);
}

Result<void> CryptoEngine::verify_signature(const Packet& packet, const PublicKey& public_key) {
    if (!public_key.is_valid()) {
        return Result<void>(PacketErrorCode::InvalidPublicKey,
            "Invalid public key for signature verification");
    }

    const auto& signature = packet.signature();
    if (signature.size() != SIGNATURE_SIZE) {
        return Result<void>(PacketErrorCode::InvalidSignature,
            "Packet signature has incorrect size (expected 64 bytes)");
    }

    std::vector<uint8_t> signed_bytes = compute_signed_bytes(packet);

#ifdef HAVE_LIBSODIUM
    if (crypto_sign_verify_detached(
            signature.data(),
            signed_bytes.data(), signed_bytes.size(),
            public_key.data()) != 0) {
        return Result<void>(PacketErrorCode::InvalidSignature,
            "Ed25519 signature verification failed");
    }
#else
#ifndef RELAYX_ALLOW_STUB_CRYPTO
#error "Building without libsodium produces insecure binaries. Define RELAYX_ALLOW_STUB_CRYPTO to override."
#endif
    // Development stub check
    if (signature[0] != 0xAA) {
        return Result<void>(PacketErrorCode::InvalidSignature,
            "Signature verification failed (stub mode)");
    }
#endif

    return Result<void>(true);
}

Result<std::vector<uint8_t>> CryptoEngine::encrypt_payload(
    const std::vector<uint8_t>& plaintext,
    const std::vector<uint8_t>& aad,
    const std::vector<uint8_t>& key,
    const uint8_t* nonce_24bytes
) {
    if (key.size() != SYMMETRIC_KEY_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::EncryptionFailed,
            "Encryption key must be exactly 32 bytes");
    }
    if (nonce_24bytes == nullptr) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::EncryptionFailed,
            "Nonce pointer must not be null");
    }
    if (plaintext.size() > MAX_PAYLOAD_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::PayloadTooLarge,
            "Plaintext exceeds maximum payload size");
    }

    std::vector<uint8_t> ciphertext(plaintext.size() + AEAD_TAG_SIZE);

#ifdef HAVE_LIBSODIUM
    unsigned long long clen = 0;
    if (crypto_aead_xchacha20poly1305_ietf_encrypt(
            ciphertext.data(), &clen,
            plaintext.data(), plaintext.size(),
            aad.empty() ? nullptr : aad.data(), aad.size(),
            nullptr, nonce_24bytes, key.data()) != 0) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::EncryptionFailed,
            "XChaCha20-Poly1305 AEAD encryption failed");
    }
    ciphertext.resize(static_cast<std::size_t>(clen));
#else
#ifndef RELAYX_ALLOW_STUB_CRYPTO
#error "Building without libsodium produces insecure binaries. Define RELAYX_ALLOW_STUB_CRYPTO to override."
#endif
    // Development stub: XOR with 0x42 + 16-byte sentinel tag
    for (std::size_t i = 0; i < plaintext.size(); ++i) {
        ciphertext[i] = plaintext[i] ^ 0x42;
    }
    std::fill(ciphertext.begin() + plaintext.size(), ciphertext.end(), 0xBB);
#endif

    return Result<std::vector<uint8_t>>(std::move(ciphertext));
}

Result<std::vector<uint8_t>> CryptoEngine::decrypt_payload(
    const std::vector<uint8_t>& ciphertext,
    const std::vector<uint8_t>& aad,
    const std::vector<uint8_t>& key,
    const uint8_t* nonce_24bytes
) {
    if (key.size() != SYMMETRIC_KEY_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::DecryptionFailed,
            "Decryption key must be exactly 32 bytes");
    }
    if (nonce_24bytes == nullptr) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::DecryptionFailed,
            "Nonce pointer must not be null");
    }
    if (ciphertext.size() < AEAD_TAG_SIZE) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::DecryptionFailed,
            "Ciphertext too short to contain authentication tag");
    }

    std::vector<uint8_t> plaintext(ciphertext.size() - AEAD_TAG_SIZE);

#ifdef HAVE_LIBSODIUM
    unsigned long long mlen = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(
            plaintext.data(), &mlen,
            nullptr,
            ciphertext.data(), ciphertext.size(),
            aad.empty() ? nullptr : aad.data(), aad.size(),
            nonce_24bytes, key.data()) != 0) {
        return Result<std::vector<uint8_t>>(PacketErrorCode::DecryptionFailed,
            "XChaCha20-Poly1305 AEAD authentication/decryption failed");
    }
    plaintext.resize(static_cast<std::size_t>(mlen));
#else
#ifndef RELAYX_ALLOW_STUB_CRYPTO
#error "Building without libsodium produces insecure binaries. Define RELAYX_ALLOW_STUB_CRYPTO to override."
#endif
    // Development stub: reverse the XOR stub encryption
    for (std::size_t i = 0; i < plaintext.size(); ++i) {
        plaintext[i] = ciphertext[i] ^ 0x42;
    }
#endif

    return Result<std::vector<uint8_t>>(std::move(plaintext));
}

} // namespace relayx
