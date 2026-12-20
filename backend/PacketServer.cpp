// PacketServer.cpp — Phase 6 HTTP backend implementation.
// See PacketServer.hpp for the API contract and safety notes.

#include "PacketServer.hpp"
#include "DashboardHtml.hpp"

// httplib is a FetchContent header-only dependency.
#include "httplib.h"

#include "relayx/common/Constants.hpp"
#include "relayx/common/Types.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/TrustPolicy.hpp"

#include "sqlite3.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace relayx {
namespace backend {

// ── Hex utilities ─────────────────────────────────────────────────────────────

static bool is_hex_char(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static uint8_t hex_digit(char c) {
    if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(c - 'a' + 10);
    return static_cast<uint8_t>(c - 'A' + 10);
}

// Returns false if src contains non-hex characters or has odd length.
static bool hex_decode(const std::string& src, std::vector<uint8_t>& out) {
    if (src.size() % 2 != 0) return false;
    out.clear();
    out.reserve(src.size() / 2);
    for (std::size_t i = 0; i < src.size(); i += 2) {
        if (!is_hex_char(src[i]) || !is_hex_char(src[i + 1])) return false;
        out.push_back(static_cast<uint8_t>(
            (hex_digit(src[i]) << 4) | hex_digit(src[i + 1])
        ));
    }
    return true;
}

// ── Minimal JSON helpers (no external JSON lib) ───────────────────────────────

// Extract the string value for a key in a flat JSON object.
// Returns false if the key is absent or the value is not a quoted string.
static bool json_get_string(const std::string& json,
                             const std::string& key,
                             std::string& out) {
    // Look for "key":
    std::string search = "\"" + key + "\"";
    auto pos = json.find(search);
    if (pos == std::string::npos) return false;
    pos += search.size();
    // Skip whitespace and colon.
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == ':'))
        ++pos;
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos; // skip opening quote
    std::string value;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            ++pos; // skip escape
        }
        value += json[pos++];
    }
    if (pos >= json.size()) return false; // unterminated string
    out = std::move(value);
    return true;
}

// ── SQLite helpers ────────────────────────────────────────────────────────────

static void log_sqlite_err(const char* op, sqlite3* db) {
    std::cerr << "[backend] SQLite " << op << ": " << sqlite3_errmsg(db) << "\n";
}

bool PacketServer::open_db(const std::string& db_path) {
    int rc = sqlite3_open(db_path.c_str(), &db_);
    if (rc != SQLITE_OK) {
        std::cerr << "[backend] Cannot open DB: " << sqlite3_errmsg(db_) << "\n";
        return false;
    }
    sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA busy_timeout=5000;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
    return ensure_schema();
}

bool PacketServer::ensure_schema() {
    const char* sql =
        "CREATE TABLE IF NOT EXISTS backend_packets ("
        "  message_id TEXT NOT NULL PRIMARY KEY,"
        "  blob       BLOB NOT NULL,"
        "  received_at INTEGER NOT NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_bp_received ON backend_packets(received_at);";
    char* errmsg = nullptr;
    int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        std::cerr << "[backend] Schema error: " << (errmsg ? errmsg : "?") << "\n";
        sqlite3_free(errmsg);
        return false;
    }
    return true;
}

// ── PacketServer ──────────────────────────────────────────────────────────────

PacketServer::PacketServer(const std::string& db_path)
    : svr_(std::make_unique<httplib::Server>())
{
    if (CryptoEngine::initialize().is_err()) {
        throw std::runtime_error("Cryptography initialization failed");
    }
    svr_->set_payload_max_length(relayx::MAX_PACKET_SIZE * 2 + 256);
    svr_->set_default_headers({{"Cache-Control", "no-store"}, {"X-Content-Type-Options", "nosniff"}});
    if (!open_db(db_path)) {
        throw std::runtime_error("PacketServer: failed to open backend DB at " + db_path);
    }

    // Register routes.
    svr_->Post("/api/v1/packets",
        [this](const httplib::Request& req, httplib::Response& res) {
            handle_ingest(req, res);
        });

    svr_->Get("/api/v1/packets",
        [this](const httplib::Request& req, httplib::Response& res) {
            handle_list(req, res);
        });

    svr_->Get("/health",
        [this](const httplib::Request& req, httplib::Response& res) {
            handle_health(req, res);
        });

    svr_->Get("/dashboard",
        [this](const httplib::Request& req, httplib::Response& res) {
            handle_dashboard(req, res);
        });

    // Redirect bare root to dashboard.
    svr_->Get("/",
        [](const httplib::Request& /*req*/, httplib::Response& res) {
            res.status = 302;
            res.set_header("Location", "/dashboard");
        });
}

PacketServer::~PacketServer() {
    stop();
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool PacketServer::listen(const std::string& host, int port) {
    return svr_->listen(host.c_str(), port);
}

void PacketServer::stop() {
    if (svr_) svr_->stop();
}

bool PacketServer::is_running() const {
    return svr_ && svr_->is_running();
}

int64_t PacketServer::stored_count() const {
    if (!db_) return 0;
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_,
        "SELECT COUNT(*) FROM backend_packets;", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return 0;
    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

void PacketServer::handle_health(const httplib::Request& /*req*/,
                                  httplib::Response& res) {
    res.set_content("{\"status\":\"ok\"}", "application/json");
    res.status = 200;
}

void PacketServer::handle_ingest(const httplib::Request& req,
                                  httplib::Response& res) {
    // Enforce request body size cap.
    // Hex blob: MAX_PACKET_SIZE * 2 chars. JSON overhead ~64 bytes.
    constexpr std::size_t MAX_BODY = relayx::MAX_PACKET_SIZE * 2 + 256;
    if (req.body.size() > MAX_BODY) {
        res.status = 400;
        res.set_content("{\"error\":\"request body too large\"}", "application/json");
        return;
    }

    // Parse message_id.
    std::string message_id;
    if (!json_get_string(req.body, "message_id", message_id) || message_id.empty()) {
        res.status = 400;
        res.set_content("{\"error\":\"missing or empty message_id\"}", "application/json");
        return;
    }
    // Sanity-check message_id length (UUID v4 = 36 chars).
    if (message_id.size() > 64) {
        res.status = 400;
        res.set_content("{\"error\":\"message_id too long\"}", "application/json");
        return;
    }

    // Parse blob_hex.
    std::string blob_hex;
    if (!json_get_string(req.body, "blob_hex", blob_hex) || blob_hex.empty()) {
        res.status = 400;
        res.set_content("{\"error\":\"missing or empty blob_hex\"}", "application/json");
        return;
    }

    std::vector<uint8_t> blob;
    if (!hex_decode(blob_hex, blob)) {
        res.status = 400;
        res.set_content("{\"error\":\"invalid hex in blob_hex\"}", "application/json");
        return;
    }

    if (blob.size() > relayx::MAX_PACKET_SIZE) {
        res.status = 400;
        res.set_content("{\"error\":\"blob exceeds MAX_PACKET_SIZE\"}", "application/json");
        return;
    }

    // Deserialization and validation of packet wire format
    auto deser = Serializer::deserialize(blob.data(), blob.size());
    if (deser.is_err()) {
        res.status = 400;
        res.set_content("{\"error\":\"malformed packet blob\"}", "application/json");
        return;
    }
    const Packet& pkt = deser.value();

    auto val_res = PacketValidator::validate(pkt);
    if (val_res.is_err()) {
        res.status = 400;
        res.set_content("{\"error\":\"packet validation failed\"}", "application/json");
        return;
    }

    // Only authenticated V2 packets are accepted by the gateway.
    if (pkt.protocol_version().value() != 2) {
        res.status = 403;
        res.set_content("{\"error\":\"authenticated protocol required\"}", "application/json");
        return;
    }
    {
        DefaultTrustPolicy trust_policy;
        if (!trust_policy.is_trusted(pkt.origin_device_id(), pkt.public_key())) {
            res.status = 403;
            res.set_content("{\"error\":\"untrusted origin device identity\"}", "application/json");
            return;
        }
        auto verify_res = CryptoEngine::verify_signature(pkt, pkt.public_key());
        if (verify_res.is_err()) {
            res.status = 403;
            res.set_content("{\"error\":\"signature verification failed\"}", "application/json");
            return;
        }
    }

    // Check duplicate — query first to return 200 (not 201) for existing entries.
    {
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db_,
            "SELECT 1 FROM backend_packets WHERE message_id=?1 LIMIT 1;",
            -1, &stmt, nullptr);
        if (rc != SQLITE_OK) { log_sqlite_err("prepare-dup-check", db_); res.status = 500; return; }
        sqlite3_bind_text(stmt, 1, message_id.c_str(), -1, SQLITE_STATIC);
        bool exists = (sqlite3_step(stmt) == SQLITE_ROW);
        sqlite3_finalize(stmt);

        if (exists) {
            // Duplicate — backend already has it.
            res.status = 200;
            res.set_content("{\"status\":\"duplicate\"}", "application/json");
            return;
        }
    }

    // Insert new packet.
    {
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db_,
            "INSERT INTO backend_packets(message_id, blob, received_at) VALUES(?1,?2,?3);",
            -1, &stmt, nullptr);
        if (rc != SQLITE_OK) { log_sqlite_err("prepare-insert", db_); res.status = 500; return; }

        sqlite3_bind_text(stmt, 1, message_id.c_str(), -1, SQLITE_STATIC);
        sqlite3_bind_blob(stmt, 2, blob.data(), static_cast<int>(blob.size()), SQLITE_STATIC);

        // Use strftime epoch seconds.
        sqlite3_bind_int64(stmt, 3, static_cast<int64_t>(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count()
        ));

        rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) {
            log_sqlite_err("insert", db_);
            res.status = 500;
            res.set_content("{\"error\":\"storage failure\"}", "application/json");
            return;
        }
    }

    // Log message_id only (no blob contents, keys or payloads).
    std::cout << "[backend] accepted packet " << message_id << "\n";

    res.status = 201;
    res.set_content("{\"status\":\"accepted\"}", "application/json");
}

// ── Phase 7: JSON string escaping ─────────────────────────────────────────────

static std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

// ── Phase 7: GET /api/v1/packets ──────────────────────────────────────────────

void PacketServer::handle_list(const httplib::Request& /*req*/,
                               httplib::Response& res) {
    if (!db_) { res.status = 500; return; }

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_,
        "SELECT message_id, blob, received_at FROM backend_packets "
        "ORDER BY received_at DESC LIMIT 500;",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        log_sqlite_err("list-prepare", db_);
        res.status = 500;
        return;
    }

    std::string body = "{\"packets\":[";
    bool first = true;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* mid = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        const void* blob_data = sqlite3_column_blob(stmt, 1);
        int         blob_len  = sqlite3_column_bytes(stmt, 1);
        int64_t     recv_at   = sqlite3_column_int64(stmt, 2);

        if (!mid || !blob_data || blob_len <= 0) continue;

        const auto* raw = reinterpret_cast<const uint8_t*>(blob_data);
        auto pkt_res = Serializer::deserialize(raw, static_cast<std::size_t>(blob_len));

        if (!first) body += ',';
        first = false;
        body += '{';
        body += "\"message_id\":\"" + json_escape(std::string(mid)) + "\"";
        body += ",\"received_at\":"  + std::to_string(recv_at);
        body += ",\"blob_bytes\":"   + std::to_string(blob_len);

        if (pkt_res.is_ok()) {
            const Packet& pkt = pkt_res.value();
            // Protocol metadata only — payload is encrypted ciphertext, never emitted.
            body += ",\"protocol_version\":" + std::to_string(pkt.protocol_version().value());
            body += ",\"packet_type\":\""  + json_escape(to_string(pkt.packet_type())) + "\"";
            body += ",\"priority\":\""     + json_escape(to_string(pkt.priority()))    + "\"";
            body += ",\"ttl\":"            + std::to_string(pkt.ttl());
            body += ",\"hop_count\":"      + std::to_string(pkt.hop_count());
            body += ",\"created_at\":"     + std::to_string(pkt.created_at());
            body += ",\"expires_at\":"     + std::to_string(pkt.expires_at());
            body += ",\"origin_device_id\":\"" + json_escape(pkt.origin_device_id().to_string()) + "\"";
            body += ",\"payload_bytes\":"  + std::to_string(pkt.payload().size());
        }

        body += '}';
    }
    sqlite3_finalize(stmt);

    body += "],\"count\":";
    body += std::to_string(stored_count());
    body += '}';

    res.set_content(body, "application/json");
    res.status = 200;
}

// ── Phase 7: GET /dashboard ────────────────────────────────────────────────────

void PacketServer::handle_dashboard(const httplib::Request& /*req*/,
                                    httplib::Response& res) {
    res.set_content(DASHBOARD_HTML, "text/html; charset=utf-8");
    res.status = 200;
}

} // namespace backend
} // namespace relayx
