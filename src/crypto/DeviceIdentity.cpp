#include "relayx/crypto/DeviceIdentity.hpp"
#include <sstream>
#include <iomanip>

#ifdef HAVE_LIBSODIUM
#include <sodium.h>
#endif

namespace relayx {

DeviceIdentity::DeviceIdentity(PublicKey public_key, std::optional<PrivateKey> private_key)
    : device_id_(derive_device_id(public_key)),
      public_key_(std::move(public_key)),
      private_key_(std::move(private_key)) {}

DeviceIdentity::DeviceIdentity(PublicKey public_key)
    : device_id_(derive_device_id(public_key)),
      public_key_(std::move(public_key)),
      private_key_(std::nullopt) {}

DeviceId DeviceIdentity::derive_device_id(const PublicKey& public_key) {
    if (!public_key.is_valid()) {
        return DeviceId();
    }

    uint8_t hash[8] = {0};

#ifdef HAVE_LIBSODIUM
    // BLAKE2b-64-bit hash of Ed25519 public key
    crypto_generichash(hash, sizeof(hash),
                       public_key.data(), public_key.size(),
                       nullptr, 0);
#else
    // Fallback XOR accumulation (not secure — development only)
    for (std::size_t i = 0; i < public_key.size(); ++i) {
        hash[i % 8] ^= public_key.data()[i];
    }
#endif

    // Encode as "DEV-<16 hex chars>" (max 20 chars, well within MAX_DEVICE_ID_LENGTH=64)
    std::stringstream ss;
    ss << "DEV-" << std::hex << std::setfill('0');
    for (uint8_t b : hash) {
        ss << std::setw(2) << static_cast<int>(b);
    }
    return DeviceId(ss.str());
}

Result<DeviceIdentity> DeviceIdentity::generate() {
#ifdef HAVE_LIBSODIUM
    // sodium_init() is idempotent — safe to call multiple times
    if (sodium_init() < 0) {
        return Result<DeviceIdentity>(PacketErrorCode::MalformedPacket,
            "libsodium initialization failed for key generation");
    }
    std::vector<uint8_t> pk(PublicKey::KEY_SIZE);
    std::vector<uint8_t> sk(PrivateKey::KEY_SIZE);
    if (crypto_sign_keypair(pk.data(), sk.data()) != 0) {
        return Result<DeviceIdentity>(PacketErrorCode::MalformedPacket,
            "Ed25519 key pair generation failed");
    }
    PublicKey pub_key(std::move(pk));
    PrivateKey priv_key(std::move(sk));
    return Result<DeviceIdentity>(
        DeviceIdentity(std::move(pub_key), std::move(priv_key)));
#else
#ifndef RELAYX_ALLOW_STUB_CRYPTO
#error "Building without libsodium produces insecure binaries. Define RELAYX_ALLOW_STUB_CRYPTO to override."
#endif
    // Development stub key pair generation when building without libsodium
    static uint8_t stub_counter = 0x10;
    stub_counter++;
    std::vector<uint8_t> pk(PublicKey::KEY_SIZE, stub_counter);
    std::vector<uint8_t> sk(PrivateKey::KEY_SIZE, stub_counter + 1);
    PublicKey pub_key(std::move(pk));
    PrivateKey priv_key(std::move(sk));
    return Result<DeviceIdentity>(
        DeviceIdentity(std::move(pub_key), std::move(priv_key)));
#endif
}

} // namespace relayx
