#ifndef RELAYX_GATEWAY_IGATEWAY_BACKEND_HPP
#define RELAYX_GATEWAY_IGATEWAY_BACKEND_HPP

// IGatewayBackend.hpp — Phase 6 abstract gateway-to-backend transport contract.
//
// Decouples gateway synchronization logic from the HTTP implementation.
// Implementations: GatewayClient (HTTP) and MockGatewayBackend (tests).
//
// Submit contract:
//   A single packet is submitted as its canonical serialized BLOB plus its
//   message_id.  The backend de-duplicates by message_id.  Returns:
//     OK          — packet accepted and acknowledged (transition to DELIVERED).
//     Duplicate   — packet already present on backend (transition to DELIVERED).
//     Rejected    — packet is malformed or violates backend policy (drop from sync).
//     Unavailable — transient failure; leave in PENDING_FORWARD for retry.
//
// Thread safety: implementations must be callable from a single thread at a time.

#include <cstdint>
#include <string>
#include <vector>

namespace relayx {
namespace gateway {

enum class SubmitResult : uint8_t {
    OK          = 0,  // Backend accepted and acknowledged.
    Duplicate   = 1,  // Backend already has this message_id — treat as OK.
    Rejected    = 2,  // Malformed / policy violation — do not retry.
    Unavailable = 3,  // Transient failure (network, timeout, 5xx) — retry later.
};

struct SubmitRequest {
    std::string              message_id;  // UUID v4 string
    std::vector<uint8_t>     blob;        // Canonical Serializer::serialize() output
};

class IGatewayBackend {
public:
    virtual ~IGatewayBackend() = default;

    // Submit a single packet blob to the backend.
    virtual SubmitResult submit(const SubmitRequest& req) = 0;

    // Human-readable name for logging (e.g. "HTTP http://127.0.0.1:8080").
    virtual const char* name() const noexcept = 0;
};

} // namespace gateway
} // namespace relayx

#endif // RELAYX_GATEWAY_IGATEWAY_BACKEND_HPP
