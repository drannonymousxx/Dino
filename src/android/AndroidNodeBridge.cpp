// AndroidNodeBridge.cpp — Phase 8/9 platform bridge implementation.

#include "AndroidNodeBridge.hpp"

#include "relayx/common/Constants.hpp"
#include "relayx/common/ProtocolVersion.hpp"
#include "relayx/common/MessageId.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/protocol/Serializer.hpp"

#include "../../gateway/GatewaySync.hpp"
#include "../../gateway/GatewayClient.hpp"

#include <chrono>
#include <iomanip>
#include <sstream>
#ifdef HAVE_LIBSODIUM
#include <sodium.h>
#endif

namespace relayx {
namespace android {

static uint64_t now_epoch() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
}

static std::string hex_encode(const uint8_t* data, std::size_t len) {
    std::ostringstream oss;
    for (std::size_t i = 0; i < len; ++i) {
        oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(data[i]);
    }
    return oss.str();
}

static std::vector<uint8_t> hex_decode(const std::string& hex) {
    if (hex.length() % 2 != 0) return {};
    std::vector<uint8_t> bytes;
    bytes.reserve(hex.length() / 2);
    for (std::size_t i = 0; i < hex.length(); i += 2) {
        std::string byteString = hex.substr(i, 2);
        char* endPtr = nullptr;
        unsigned long byteVal = std::strtoul(byteString.c_str(), &endPtr, 16);
        if (*endPtr != '\0') return {};
        bytes.push_back(static_cast<uint8_t>(byteVal));
    }
    return bytes;
}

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

static bool parse_url_host_port(const std::string& url, std::string& host, int& port) {
    host = "127.0.0.1";
    port = 8080;

    std::string s = url;
    if (s.rfind("http://", 0) != 0) return false;
    s = s.substr(7);
    if (s.empty() || s.find_first_of("/@?#\\ \t\r\n") != std::string::npos) return false;

    auto pos = s.find(':');
    if (pos != std::string::npos) {
        host = s.substr(0, pos);
        try {
            std::size_t consumed = 0;
            const std::string port_string = s.substr(pos + 1);
            port = std::stoi(port_string, &consumed);
            if (consumed != port_string.size()) return false;
        } catch (...) {
            return false;
        }
    } else if (!s.empty()) {
        host = s;
    }
    return !host.empty() && port > 0 && port <= 65535;
}

std::string AndroidNodeBridge::version_string() {
    return "RelayX C++20 Core v0.1.0 (Protocol v2)";
}

std::string AndroidNodeBridge::generate_identity_json() {
    if (CryptoEngine::initialize().is_err()) return "{}";
    auto gen_res = DeviceIdentity::generate();
    if (gen_res.is_err()) {
        return "{}";
    }
    const auto& identity = gen_res.value();

    auto pub_bytes = identity.public_key().bytes();
    std::string pub_hex = hex_encode(pub_bytes.data(), pub_bytes.size());
    std::string dev_id  = identity.device_id().to_string();

    std::string json = "{";
    json += "\"device_id\":\"" + json_escape(dev_id) + "\",";
    json += "\"public_key_hex\":\"" + json_escape(pub_hex) + "\"";
    if (identity.private_key().has_value()) {
        auto priv_bytes = identity.private_key().value().bytes();
        std::string priv_hex = hex_encode(priv_bytes.data(), priv_bytes.size());
        json += ",\"private_key_hex\":\"" + json_escape(priv_hex) + "\"";
    }
    json += "}";
    return json;
}

AndroidNodeBridge::AndroidNodeBridge(
    DeviceIdentity identity,
    SqliteStore store,
    bool is_gateway
) : identity_(std::move(identity)),
    store_(std::move(store)),
    is_gateway_(is_gateway) {
    setup_inbound_pipeline();
}

static std::string compute_replay_id(const Packet& packet) {
    if (packet.protocol_version().value() == 2) {
        if (packet.nonce().size() != NONCE_SIZE) return {};
        return "v2:" + hex_encode(packet.nonce().data(), packet.nonce().size());
    }
    return "v1:" + packet.origin_device_id().to_string() + ":" + std::to_string(packet.created_at()) + ":" + std::to_string(packet.expires_at());
}

void AndroidNodeBridge::setup_inbound_pipeline() {
    transport_.set_receive_callback(
        [this](const DeviceId& /*peer_id*/, const std::vector<uint8_t>& bytes) {
            uint64_t NOW = now_epoch();

            auto deser = Serializer::deserialize(bytes.data(), bytes.size());
            if (deser.is_err()) return;
            const Packet& pkt = deser.value();

            if (PacketValidator::validate(pkt).is_err()) return;

            std::string replay_id = compute_replay_id(pkt);
            if (replay_id.empty()) return;

            if (replay_filter_.is_duplicate_or_invalid(replay_id, pkt.created_at(), pkt.expires_at(), NOW)) return;

            if (!trust_policy_.is_trusted(pkt.origin_device_id(), pkt.public_key())) return;

            if (CryptoEngine::verify_signature(pkt, pkt.public_key()).is_err()) return;

            std::string msg_id = MessageId::generate().to_string();
            if (store_.insert(msg_id, pkt, bytes, NOW).is_ok()) {
                replay_filter_.mark_seen(replay_id, pkt.expires_at());
                store_.mark_seen(replay_id, pkt.expires_at());
            }
        }
    );
}

Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode> AndroidNodeBridge::create(
    const std::string& db_path,
    const std::string& hex_pub_key,
    const std::string& hex_priv_key,
    bool is_gateway
) {
    if (CryptoEngine::initialize().is_err()) {
        return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
            StoreErrorCode::DatabaseError, "Cryptography initialization failed");
    }
    if (db_path.empty()) {
        return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
            StoreErrorCode::InvalidInput, "Database path cannot be empty");
    }

    auto store_res = SqliteStore::open(db_path);
    if (store_res.is_err()) {
        return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
            store_res.error(), store_res.error_message());
    }

    DeviceIdentity identity;
    if (hex_pub_key.empty() && hex_priv_key.empty()) {
        auto gen_res = DeviceIdentity::generate();
        if (gen_res.is_err()) {
            return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
                StoreErrorCode::DatabaseError, "Failed to generate identity");
        }
        identity = std::move(gen_res.value());
    } else if (!hex_pub_key.empty() && !hex_priv_key.empty()) {
        auto pub_bytes = hex_decode(hex_pub_key);
        auto priv_bytes = hex_decode(hex_priv_key);
        if (pub_bytes.size() != PublicKey::KEY_SIZE || priv_bytes.size() != PrivateKey::KEY_SIZE) {
            return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
                StoreErrorCode::InvalidInput, "Invalid key hex length or format");
        }
        PublicKey pub_key(std::move(pub_bytes));
        PrivateKey priv_key(std::move(priv_bytes));
        if (!pub_key.is_valid() || !priv_key.is_valid()) {
            return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
                StoreErrorCode::InvalidInput, "Constructed key material invalid");
        }
#ifdef HAVE_LIBSODIUM
        unsigned char expected_public[crypto_sign_PUBLICKEYBYTES];
        unsigned char expected_secret[crypto_sign_SECRETKEYBYTES];
        const bool valid_pair = crypto_sign_seed_keypair(expected_public, expected_secret, priv_key.data()) == 0
            && sodium_memcmp(expected_public, pub_key.data(), pub_key.size()) == 0
            && sodium_memcmp(expected_secret, priv_key.data(), priv_key.size()) == 0;
        sodium_memzero(expected_secret, sizeof expected_secret);
        if (!valid_pair) {
            return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
                StoreErrorCode::InvalidInput, "Invalid Ed25519 identity; reset the device identity");
        }
#endif
        identity = DeviceIdentity(std::move(pub_key), std::move(priv_key));
    } else {
        return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(
            StoreErrorCode::InvalidInput, "Both public and private key hex must be provided together");
    }

    auto ptr = std::unique_ptr<AndroidNodeBridge>(
        new AndroidNodeBridge(std::move(identity), std::move(store_res.value()), is_gateway)
    );
    return Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode>(std::move(ptr));
}

std::string AndroidNodeBridge::device_id_string() const {
    return identity_.device_id().to_string();
}

std::string AndroidNodeBridge::public_key_hex() const {
    auto b = identity_.public_key().bytes();
    return hex_encode(b.data(), b.size());
}

Result<std::string, PacketErrorCode> AndroidNodeBridge::create_and_sign_packet(
    PacketType type,
    Priority priority,
    uint32_t ttl,
    const std::vector<uint8_t>& payload
) {
    if (!identity_.private_key().has_value()) {
        return Result<std::string, PacketErrorCode>(
            PacketErrorCode::InvalidPrivateKey, "Node private key missing for signing");
    }

    uint64_t NOW = now_epoch();
    auto nonce = CryptoEngine::generate_nonce();
    auto key   = CryptoEngine::derive_payload_key(identity_.private_key().value());

    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(type),
        static_cast<uint8_t>(priority)
    };

    auto enc_res = CryptoEngine::encrypt_payload(payload, aad, key, nonce.data());
    if (enc_res.is_err()) {
        return Result<std::string, PacketErrorCode>(enc_res.error(), enc_res.error_message());
    }

    std::vector<uint8_t> nonce_vec(nonce.begin(), nonce.end());

    Packet pkt(
        ProtocolVersion(2), type, priority,
        ttl, 0, NOW, NOW + 3600,
        identity_.device_id(), identity_.public_key(),
        nonce_vec, enc_res.value()
    );

    auto sign_res = CryptoEngine::sign_packet(pkt, identity_.private_key().value());
    if (sign_res.is_err()) {
        return Result<std::string, PacketErrorCode>(sign_res.error(), sign_res.error_message());
    }

    auto ser_res = Serializer::serialize(pkt);
    if (ser_res.is_err()) {
        return Result<std::string, PacketErrorCode>(ser_res.error(), ser_res.error_message());
    }

    std::string msg_id = MessageId::generate().to_string();
    auto ins_res = store_.insert(msg_id, pkt, ser_res.value(), NOW);
    if (ins_res.is_err()) {
        return Result<std::string, PacketErrorCode>(
            PacketErrorCode::MalformedPacket, ins_res.error_message());
    }

    return Result<std::string, PacketErrorCode>(msg_id);
}

std::size_t AndroidNodeBridge::stored_packet_count() const {
    auto c_res = store_.count();
    return c_res.is_ok() ? static_cast<std::size_t>(c_res.value()) : 0u;
}

std::string AndroidNodeBridge::get_packet_metadata_json() const {
    std::vector<PacketRecord> records;
    auto r1 = store_.get_by_state(DeliveryState::RECEIVED);
    if (r1.is_ok()) {
        records.insert(records.end(), r1.value().begin(), r1.value().end());
    }
    auto r2 = store_.get_by_state(DeliveryState::PENDING_FORWARD);
    if (r2.is_ok()) {
        records.insert(records.end(), r2.value().begin(), r2.value().end());
    }
    auto r3 = store_.get_by_state(DeliveryState::DELIVERED);
    if (r3.is_ok()) {
        records.insert(records.end(), r3.value().begin(), r3.value().end());
    }

    std::string json = "{\"packets\":[";
    bool first = true;

    for (const auto& rec : records) {
        if (!first) json += ",";
        first = false;

        std::string state_str = (rec.state == DeliveryState::RECEIVED) ? "RECEIVED" :
                                (rec.state == DeliveryState::PENDING_FORWARD) ? "PENDING_FORWARD" : "DELIVERED";

        json += "{";
        json += "\"message_id\":\"" + json_escape(rec.message_id) + "\",";
        json += "\"state\":\"" + json_escape(state_str) + "\",";
        json += "\"received_at\":" + std::to_string(rec.received_at) + ",";
        json += "\"blob_bytes\":" + std::to_string(rec.blob.size()) + ",";
        json += "\"protocol_version\":" + std::to_string(rec.protocol_ver) + ",";
        json += "\"packet_type\":\"" + json_escape(to_string(rec.packet_type)) + "\",";
        json += "\"priority\":\"" + json_escape(to_string(rec.priority)) + "\",";
        json += "\"origin_device_id\":\"" + json_escape(rec.origin_device) + "\"";
        json += "}";
    }

    json += "],\"count\":" + std::to_string(records.size()) + "}";
    return json;
}

Result<std::size_t, PacketErrorCode> AndroidNodeBridge::sync_gateway(const std::string& backend_url) {
    if (backend_url.empty()) {
        return Result<std::size_t, PacketErrorCode>(
            PacketErrorCode::MalformedPacket, "Backend URL empty");
    }

    std::string host;
    int port = 8080;
    if (!parse_url_host_port(backend_url, host, port)) {
        return Result<std::size_t, PacketErrorCode>(
            PacketErrorCode::MalformedPacket, "Use an explicit HTTP gateway on a trusted local network");
    }

    gateway::GatewayClient client(host, port);
    gateway::GatewaySync sync_orchestrator(store_, client);

    auto stats = sync_orchestrator.sync_once(now_epoch());
    return Result<std::size_t, PacketErrorCode>(static_cast<std::size_t>(stats.submitted));
}

void AndroidNodeBridge::register_peer(const std::string& peer_id_str, bool connected) {
    transport_.register_peer(DeviceId(peer_id_str), connected);
}

void AndroidNodeBridge::unregister_peer(const std::string& peer_id_str) {
    transport_.unregister_peer(DeviceId(peer_id_str));
}

Result<void, TransportErrorCode>
AndroidNodeBridge::receive_peer_bytes(const std::string& peer_id_str, const std::vector<uint8_t>& chunk) {
    return transport_.receive_chunk(DeviceId(peer_id_str), chunk);
}

std::vector<uint8_t> AndroidNodeBridge::get_pending_outbound(const std::string& peer_id_str, std::size_t max_bytes) {
    return transport_.get_pending_outbound(DeviceId(peer_id_str), max_bytes);
}

} // namespace android
} // namespace relayx
