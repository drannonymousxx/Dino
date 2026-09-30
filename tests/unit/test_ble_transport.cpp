// test_ble_transport.cpp — Phase 9 unit tests for real-device BLE byte transport.
// Covers: BLE transport framing, chunk reassembly, connection lifecycle, and security pipeline.

#include <gtest/gtest.h>

#include "relayx/transport/BleTransport.hpp"
#include "AndroidNodeBridge.hpp"
#include "relayx/common/Constants.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace relayx {
namespace transport {
namespace {

static std::string make_db_path(const std::string& label) {
    static int counter = 0;
    static const auto seed = static_cast<uint32_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);
    auto tmp = std::filesystem::temp_directory_path()
               / ("ble_test_" + label + "_"
                  + std::to_string(seed) + "_"
                  + std::to_string(++counter) + ".db");
    return tmp.string();
}

TEST(BleTransportTest, PeerRegistrationAndConnectionLifecycle) {
    BleTransport transport;
    DeviceId peer_a("dev_peer_a");

    EXPECT_FALSE(transport.is_connected(peer_a));

    transport.register_peer(peer_a, true);
    EXPECT_TRUE(transport.is_connected(peer_a));

    transport.set_connected(peer_a, false);
    EXPECT_FALSE(transport.is_connected(peer_a));

    transport.unregister_peer(peer_a);
    EXPECT_FALSE(transport.is_connected(peer_a));
}

TEST(BleTransportTest, SendFramesWithLengthHeader) {
    BleTransport transport;
    DeviceId peer_a("dev_peer_a");

    transport.register_peer(peer_a, true);

    std::vector<uint8_t> payload = {'B', 'L', 'E', ' ', 'F', 'r', 'a', 'm', 'e'};
    auto send_res = transport.send(peer_a, payload);
    ASSERT_TRUE(send_res.is_ok());

    auto outbound = transport.get_pending_outbound(peer_a, 100);
    ASSERT_EQ(outbound.size(), 4u + payload.size());

    // Verify 4-byte big-endian header
    uint32_t len = (static_cast<uint32_t>(outbound[0]) << 24) |
                   (static_cast<uint32_t>(outbound[1]) << 16) |
                   (static_cast<uint32_t>(outbound[2]) << 8)  |
                    static_cast<uint32_t>(outbound[3]);
    EXPECT_EQ(len, payload.size());
}

TEST(BleTransportTest, ReceiveChunkReassembly) {
    BleTransport transport;
    DeviceId peer_a("dev_peer_a");
    transport.register_peer(peer_a, true);

    std::vector<uint8_t> received_bytes;
    transport.set_receive_callback([&](const DeviceId& src, const std::vector<uint8_t>& bytes) {
        EXPECT_EQ(src.to_string(), peer_a.to_string());
        received_bytes = bytes;
    });

    std::vector<uint8_t> frame = {'R', 'L', 'X', '2', ' ', 'D', 'a', 't', 'a'};
    uint32_t len = static_cast<uint32_t>(frame.size());

    std::vector<uint8_t> chunk1 = {
        static_cast<uint8_t>((len >> 24) & 0xFF),
        static_cast<uint8_t>((len >> 16) & 0xFF),
        static_cast<uint8_t>((len >> 8) & 0xFF),
        static_cast<uint8_t>(len & 0xFF),
        'R', 'L', 'X'
    };
    std::vector<uint8_t> chunk2 = {'2', ' ', 'D', 'a', 't', 'a'};

    // Deliver partial chunk 1
    auto r1 = transport.receive_chunk(peer_a, chunk1);
    EXPECT_TRUE(r1.is_ok());
    EXPECT_TRUE(received_bytes.empty()); // Not complete yet

    // Deliver chunk 2
    auto r2 = transport.receive_chunk(peer_a, chunk2);
    EXPECT_TRUE(r2.is_ok());
    EXPECT_EQ(received_bytes, frame);
}

TEST(BleTransportTest, OversizedHeaderRejected) {
    BleTransport transport;
    DeviceId peer_a("dev_peer_a");
    transport.register_peer(peer_a, true);

    uint32_t invalid_len = static_cast<uint32_t>(MAX_PACKET_SIZE + 500);
    std::vector<uint8_t> invalid_chunk = {
        static_cast<uint8_t>((invalid_len >> 24) & 0xFF),
        static_cast<uint8_t>((invalid_len >> 16) & 0xFF),
        static_cast<uint8_t>((invalid_len >> 8) & 0xFF),
        static_cast<uint8_t>(invalid_len & 0xFF),
        1, 2, 3
    };

    auto res = transport.receive_chunk(peer_a, invalid_chunk);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), TransportErrorCode::PayloadTooLarge);
}

TEST(BleTransportTest, AndroidNodeBridgeBlePipelineIntegration) {
    std::string db_path = make_db_path("ble_node");
    auto node_res = android::AndroidNodeBridge::create(db_path, "", "", false);
    ASSERT_TRUE(node_res.is_ok());

    auto sender_node = std::move(node_res.value());

    std::string rx_db_path = make_db_path("ble_rx_node");
    auto rx_res = android::AndroidNodeBridge::create(rx_db_path, "", "", false);
    ASSERT_TRUE(rx_res.is_ok());

    auto rx_node = std::move(rx_res.value());
    std::string peer_sender_id = sender_node->device_id_string();

    rx_node->register_peer(peer_sender_id, true);

    // Sender creates and signs packet
    std::vector<uint8_t> payload = {'E', 'm', 'e', 'r', 'g', 'e', 'n', 'c', 'y'};
    auto pkt_res = sender_node->create_and_sign_packet(
        PacketType::MESSAGE, Priority::CRITICAL, 3, payload
    );
    ASSERT_TRUE(pkt_res.is_ok());

    // Sender prepares chunk over BleTransport
    sender_node->register_peer("receiver_node", true);
    auto raw_res = sender_node->ble_transport().send(DeviceId("receiver_node"), payload);
    ASSERT_TRUE(raw_res.is_ok());

    auto chunk = sender_node->get_pending_outbound("receiver_node", 1000);
    ASSERT_FALSE(chunk.empty());

    // Deliver chunk to receiver node
    auto recv_res = rx_node->receive_peer_bytes(peer_sender_id, chunk);
    EXPECT_TRUE(recv_res.is_ok());
}

} // namespace
} // namespace transport
} // namespace relayx
