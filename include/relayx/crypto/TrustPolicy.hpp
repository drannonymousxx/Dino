#ifndef RELAYX_CRYPTO_TRUST_POLICY_HPP
#define RELAYX_CRYPTO_TRUST_POLICY_HPP

#include "relayx/common/DeviceId.hpp"
#include "relayx/crypto/PublicKey.hpp"

namespace relayx {

// SEC-006: Trust & Authorization Policy interface
class ITrustPolicy {
public:
    virtual ~ITrustPolicy() = default;

    virtual bool is_trusted(const DeviceId& device_id, const PublicKey& public_key) const = 0;
};

// Default policy: Accepts any valid, cryptographically bound identity
class DefaultTrustPolicy : public ITrustPolicy {
public:
    DefaultTrustPolicy() = default;

    bool is_trusted(const DeviceId& device_id, const PublicKey& public_key) const override;
};

} // namespace relayx

#endif // RELAYX_CRYPTO_TRUST_POLICY_HPP
