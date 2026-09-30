// GatewayClient.cpp — Phase 6 HTTP IGatewayBackend implementation.

#include "GatewayClient.hpp"

#include "httplib.h"

#include <iomanip>
#include <iostream>
#include <sstream>

namespace relayx {
namespace gateway {

// ── Hex encoding ─────────────────────────────────────────────────────────────

static std::string to_hex(const std::vector<uint8_t>& bytes) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (uint8_t b : bytes) {
        oss << std::setw(2) << static_cast<unsigned>(b);
    }
    return oss.str();
}

// ── GatewayClient ─────────────────────────────────────────────────────────────

GatewayClient::GatewayClient(std::string host, int port, int timeout_s)
    : host_(std::move(host))
    , port_(port)
    , timeout_s_(timeout_s)
    , name_("HTTP http://" + host_ + ":" + std::to_string(port_))
{}

SubmitResult GatewayClient::submit(const SubmitRequest& req) {
    httplib::Client cli(host_.c_str(), port_);
    cli.set_connection_timeout(timeout_s_, 0);
    cli.set_read_timeout(timeout_s_, 0);
    cli.set_write_timeout(timeout_s_, 0);

    // Build JSON body. Log message_id only — blob contents are not logged.
    std::string body =
        "{\"message_id\":\"" + req.message_id + "\""
        ",\"blob_hex\":\""   + to_hex(req.blob) + "\"}";

    auto response = cli.Post("/api/v1/packets", body, "application/json");

    if (!response) {
        std::cerr << "[gateway] submit failed (no response) for " << req.message_id << "\n";
        return SubmitResult::Unavailable;
    }

    switch (response->status) {
        case 201: return SubmitResult::OK;
        case 200: return SubmitResult::Duplicate;
        case 400: return SubmitResult::Rejected;
        default:
            std::cerr << "[gateway] submit HTTP " << response->status
                      << " for " << req.message_id << "\n";
            return SubmitResult::Unavailable;
    }
}

} // namespace gateway
} // namespace relayx
