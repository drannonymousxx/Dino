#ifndef RELAYX_ANDROID_NODE_BRIDGE_HPP
#define RELAYX_ANDROID_NODE_BRIDGE_HPP

// AndroidNodeBridge.hpp — Phase 8/9 platform bridge for C++ core to Android JNI & BLE Transport.
//
// Keeps relayx_core completely platform-independent (no <jni.h> in core).
// This class encapsulates node lifecycle, identity management, packet creation &
// signing, metadata rendering, real-device BleTransport, and gateway HTTP synchronization.

#include "relayx/common/Result.hpp"
#include "relayx/common/Types.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/crypto/TrustPolicy.hpp"
#include "relayx/storage/SqliteStore.hpp"
#include "relayx/transport/BleTransport.hpp"

#include <memory>
#include <string>
#include <vector>

namespace relayx {
namespace android {

class AndroidNodeBridge {
public:
    // Factory: Creates an AndroidNodeBridge with an initialized SQLite store.
    static Result<std::unique_ptr<AndroidNodeBridge>, StoreErrorCode> create(
        const std::string& db_path,
        const std::string& hex_pub_key = "",
        const std::string& hex_priv_key = "",
        bool is_gateway = false
    );

    ~AndroidNodeBridge() = default;

    // Non-copyable, movable.
    AndroidNodeBridge(const AndroidNodeBridge&) = delete;
    AndroidNodeBridge& operator=(const AndroidNodeBridge&) = delete;
    AndroidNodeBridge(AndroidNodeBridge&&) = default;
    AndroidNodeBridge& operator=(AndroidNodeBridge&&) = default;

    // Get core version string.
    static std::string version_string();

    // Generate a fresh device identity formatted as JSON string.
    static std::string generate_identity_json();

    // Node state getters.
    std::string device_id_string() const;
    std::string public_key_hex() const;
    bool is_gateway() const { return is_gateway_; }

    // Create, encrypt, sign, and store a V2 emergency packet. Returns message_id string or error.
    Result<std::string, PacketErrorCode> create_and_sign_packet(
        PacketType type,
        Priority priority,
        uint32_t ttl,
        const std::vector<uint8_t>& payload
    );

    // Get total packet count stored in local SQLite database.
    std::size_t stored_packet_count() const;

    // Get JSON list of stored packet metadata (safe protocol headers only, no plaintext/keys).
    std::string get_packet_metadata_json() const;

    // Perform a gateway HTTP sync pass to the given backend URL.
    Result<std::size_t, PacketErrorCode> sync_gateway(const std::string& backend_url);

    // Real-device BleTransport lifecycle and byte framing interface.
    void register_peer(const std::string& peer_id_str, bool connected = true);
    void unregister_peer(const std::string& peer_id_str);
    Result<void, TransportErrorCode> receive_peer_bytes(const std::string& peer_id_str, const std::vector<uint8_t>& chunk);
    std::vector<uint8_t> get_pending_outbound(const std::string& peer_id_str, std::size_t max_bytes);

    transport::BleTransport& ble_transport() { return transport_; }

private:
    AndroidNodeBridge(
        DeviceIdentity identity,
        SqliteStore store,
        bool is_gateway
    );

    void setup_inbound_pipeline();

    DeviceIdentity identity_;
    SqliteStore store_;
    MemoryReplayFilter replay_filter_;
    DefaultTrustPolicy trust_policy_;
    transport::BleTransport transport_;
    bool is_gateway_ = false;
};

} // namespace android
} // namespace relayx

#endif // RELAYX_ANDROID_NODE_BRIDGE_HPP
