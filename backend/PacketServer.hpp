#ifndef RELAYX_BACKEND_PACKET_SERVER_HPP
#define RELAYX_BACKEND_PACKET_SERVER_HPP

// PacketServer.hpp — Phase 6/7 HTTP backend server.
//
// Exposes:
//   POST /api/v1/packets  — ingest a packet blob submitted by a gateway node.
//   GET  /api/v1/packets  — list stored packets with safe metadata (Phase 7).
//   GET  /health          — liveness check, returns 200 OK with {"status":"ok"}.
//   GET  /dashboard       — self-contained HTML monitoring dashboard (Phase 7).
//
// Request body for POST /api/v1/packets (JSON):
//   {
//     "message_id": "<uuid-v4-string>",
//     "blob_hex":   "<hex-encoded canonical packet BLOB>"
//   }
//
// Response codes:
//   201 Created     — packet accepted and stored.
//   200 OK          — packet already present (duplicate); treated as success.
//   400 Bad Request — malformed JSON, missing fields, invalid hex, or
//                     blob violates MAX_PACKET_SIZE.
//   500 Internal    — storage failure (rare).
//
// Deduplication: backed by the SQLite packets table (message_id PRIMARY KEY).
// Blob validation: size <= MAX_PACKET_SIZE; no further cryptographic validation
//                  (signature verification is out of scope for Phase 6 backend).
//
// Safety: request body size is capped at MAX_PACKET_SIZE*2 + 256 bytes
//         (hex encoding doubles blob size; +256 covers JSON wrapper).
//         Private keys, nonces and plaintext payloads are never logged.
//
// Thread safety: httplib handles requests on a thread pool. The SQLite DB
//                is opened with SQLITE_THREADSAFE=1 (enforced in CMakeLists).

#include "relayx/common/Constants.hpp"

#include <string>
#include <memory>
#include "sqlite3.h"

// Forward declaration — avoid pulling httplib into every TU that includes this.
namespace httplib {
    class Server;
    struct Request;
    struct Response;
}

namespace relayx {
namespace backend {

class PacketServer {
public:
    // Open (or create) the backend SQLite database at db_path and register
    // HTTP handlers. Throws std::runtime_error on database failure.
    explicit PacketServer(const std::string& db_path);
    ~PacketServer();

    PacketServer(const PacketServer&) = delete;
    PacketServer& operator=(const PacketServer&) = delete;

    // Start listening on host:port (blocking — call from a dedicated thread).
    // Returns false if the server could not bind the port.
    bool listen(const std::string& host, int port);

    // Stop the server from another thread.
    void stop();

    // Return the number of packets currently stored in the backend DB.
    int64_t stored_count() const;

    // True if the server is currently listening.
    bool is_running() const;

private:
    // SQLite helpers (self-contained, no dependency on SqliteStore).
    bool open_db(const std::string& db_path);
    bool ensure_schema();

    // Handler implementations.
    void handle_ingest(const httplib::Request& req, httplib::Response& res);
    void handle_health(const httplib::Request& req, httplib::Response& res);
    void handle_list(const httplib::Request& req, httplib::Response& res);    // Phase 7
    void handle_dashboard(const httplib::Request& req, httplib::Response& res); // Phase 7

    struct sqlite3* db_ = nullptr;
    std::unique_ptr<httplib::Server> svr_;
};

} // namespace backend
} // namespace relayx

#endif // RELAYX_BACKEND_PACKET_SERVER_HPP
