#ifndef RELAYX_CRYPTO_IKEY_STORE_HPP
#define RELAYX_CRYPTO_IKEY_STORE_HPP

#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/common/Result.hpp"

#include <unordered_map>
#include <memory>

namespace relayx {

// SEC-004: Key storage abstraction interface (prepares for AndroidKeyStore JNI integration)
class IKeyStore {
public:
    virtual ~IKeyStore() = default;

    virtual Result<void> save_identity(const DeviceIdentity& identity) = 0;
    virtual Result<DeviceIdentity> load_identity(const DeviceId& device_id) = 0;
    virtual bool has_identity(const DeviceId& device_id) const = 0;
    virtual Result<DeviceIdentity> get_local_identity() const = 0;
    virtual Result<void> set_local_identity(const DeviceIdentity& identity) = 0;
};

// PC development in-memory KeyStore implementation
class MemoryKeyStore : public IKeyStore {
public:
    MemoryKeyStore() = default;

    Result<void> save_identity(const DeviceIdentity& identity) override;
    Result<DeviceIdentity> load_identity(const DeviceId& device_id) override;
    bool has_identity(const DeviceId& device_id) const override;
    Result<DeviceIdentity> get_local_identity() const override;
    Result<void> set_local_identity(const DeviceIdentity& identity) override;

private:
    std::unordered_map<std::string, PublicKey> public_keys_;
    std::optional<DeviceIdentity> local_identity_;
};

} // namespace relayx

#endif // RELAYX_CRYPTO_IKEY_STORE_HPP
