#include "relayx/crypto/TrustPolicy.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"

namespace relayx {

bool DefaultTrustPolicy::is_trusted(const DeviceId& device_id, const PublicKey& public_key) const {
    if (!device_id.is_valid() || !public_key.is_valid()) {
        return false;
    }
    // Verify identity binding: DeviceId MUST equal BLAKE2b hash of public_key
    DeviceId derived = DeviceIdentity::derive_device_id(public_key);
    return derived == device_id;
}

} // namespace relayx
