#ifndef RELAYX_GATEWAY_GATEWAY_CLIENT_HPP
#define RELAYX_GATEWAY_GATEWAY_CLIENT_HPP

// GatewayClient.hpp — Phase 6 HTTP implementation of IGatewayBackend.
//
// Submits a packet blob to the backend as:
//   POST http://<host>:<port>/api/v1/packets
//   Content-Type: application/json
//   Body: {"message_id":"<uuid>","blob_hex":"<hex>"}
//
// HTTP 201 → OK (accepted).
// HTTP 200 → Duplicate (already present).
// HTTP 400 → Rejected (malformed / policy violation).
// HTTP 5xx, timeout, connection refused → Unavailable (retry later).
//
// No private keys, encryption keys or payload plaintext are transmitted or logged.

#include "IGatewayBackend.hpp"
#include <string>

namespace relayx {
namespace gateway {

class GatewayClient final : public IGatewayBackend {
public:
    // host — e.g. "127.0.0.1", port — e.g. 8080.
    // timeout_s — per-request timeout in seconds (default 10).
    GatewayClient(std::string host, int port, int timeout_s = 10);
    ~GatewayClient() override = default;

    SubmitResult submit(const SubmitRequest& req) override;

    const char* name() const noexcept override { return name_.c_str(); }

private:
    std::string host_;
    int         port_;
    int         timeout_s_;
    std::string name_;
};

} // namespace gateway
} // namespace relayx

#endif // RELAYX_GATEWAY_GATEWAY_CLIENT_HPP
