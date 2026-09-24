#ifndef RELAYX_CRYPTO_DEVICE_IDENTITY_HPP
#define RELAYX_CRYPTO_DEVICE_IDENTITY_HPP

#include "relayx/common/DeviceId.hpp"
#include "relayx/crypto/PublicKey.hpp"
#include "relayx/crypto/PrivateKey.hpp"
#include "relayx/common/Result.hpp"

#include <optional>
#include <memory>

namespace relayx {

// SEC-003: Cryptographic device identity abstraction
class DeviceIdentity {
public:
    DeviceIdentity() = default;
    // Constructor: public key + optional private key
    DeviceIdentity(PublicKey public_key, std::optional<PrivateKey> private_key);
    // Constructor: public-key-only (no private key — for remote peers)
    explicit DeviceIdentity(PublicKey public_key);

    // Factory to generate a new key pair using CSPRNG
    static Result<DeviceIdentity> generate();

    // Factory to derive DeviceId deterministically from PublicKey
    static DeviceId derive_device_id(const PublicKey& public_key);

    [[nodiscard]] const DeviceId& device_id() const noexcept { return device_id_; }
    [[nodiscard]] const PublicKey& public_key() const noexcept { return public_key_; }
    [[nodiscard]] const std::optional<PrivateKey>& private_key() const noexcept { return private_key_; }
    [[nodiscard]] bool has_private_key() const noexcept { return private_key_.has_value(); }

    [[nodiscard]] bool is_valid() const noexcept {
        return public_key_.is_valid() && device_id_.is_valid();
    }

private:
    DeviceId device_id_;
    PublicKey public_key_;
    std::optional<PrivateKey> private_key_;
};

} // namespace relayx

#endif // RELAYX_CRYPTO_DEVICE_IDENTITY_HPP
