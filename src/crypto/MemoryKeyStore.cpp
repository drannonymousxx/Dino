#include "relayx/crypto/IKeyStore.hpp"

namespace relayx {

Result<void> MemoryKeyStore::save_identity(const DeviceIdentity& identity) {
    if (!identity.is_valid()) {
        return Result<void>(PacketErrorCode::InvalidDeviceId, "Cannot save invalid identity");
    }
    public_keys_[identity.device_id().to_string()] = identity.public_key();
    return Result<void>(true);
}

Result<DeviceIdentity> MemoryKeyStore::load_identity(const DeviceId& device_id) {
    auto it = public_keys_.find(device_id.to_string());
    if (it == public_keys_.end()) {
        return Result<DeviceIdentity>(PacketErrorCode::InvalidDeviceId, "Identity not found in KeyStore");
    }
    return Result<DeviceIdentity>(DeviceIdentity(it->second));
}

bool MemoryKeyStore::has_identity(const DeviceId& device_id) const {
    return public_keys_.find(device_id.to_string()) != public_keys_.end();
}

Result<DeviceIdentity> MemoryKeyStore::get_local_identity() const {
    if (!local_identity_.has_value()) {
        return Result<DeviceIdentity>(PacketErrorCode::InvalidDeviceId, "Local identity not configured");
    }
    // Return copy of local identity with keys
    const auto& id = local_identity_.value();
    std::optional<PrivateKey> priv;
    if (id.has_private_key()) {
        priv = PrivateKey(id.private_key()->data(), id.private_key()->size());
    }
    return Result<DeviceIdentity>(DeviceIdentity(id.public_key(), std::move(priv)));
}

Result<void> MemoryKeyStore::set_local_identity(const DeviceIdentity& identity) {
    if (!identity.is_valid() || !identity.has_private_key()) {
        return Result<void>(PacketErrorCode::InvalidDeviceId, "Local identity requires valid public and private keys");
    }
    local_identity_ = DeviceIdentity(identity.public_key(), PrivateKey(identity.private_key()->data(), identity.private_key()->size()));
    save_identity(identity);
    return Result<void>(true);
}

} // namespace relayx
