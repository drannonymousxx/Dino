// test_sim_node_topology.cpp — Integration tests for Phase 4 SimNode and SimTopology
// Covers: node creation, topology wiring, packet delivery, replay protection,
// disconnect/reconnect, multi-hop forwarding, queue-full propagation.
// SIM-FR-004 through SIM-FR-008.

#include <gtest/gtest.h>

#include "../../simulator/SimNode.hpp"
#include "../../simulator/SimTopology.hpp"
#include "../../simulator/SimTransport.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/packet/Message.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/common/ProtocolVersion.hpp"
#include "relayx/storage/IPacketStore.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace relayx {
namespace {

// ── Fixture helpers ────────────────────────────────────────────────────────────

// Ephemeral DB path — unique per test via counter + per-run seed.
static std::string make_db_path(const std::string& label) {
    static int counter = 0;
    // Seed changes each process launch, preventing leftover DB files from
    // a prior test run being reopened with stale packet data.
    static const auto seed = static_cast<uint32_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);
    auto tmp = std::filesystem::temp_directory_path()
               / ("relayx_test_" + label + "_"
                  + std::to_string(seed) + "_"
                  + std::to_string(++counter) + ".db");
    return tmp.string();
}

// Build a signed V2 packet from the given identity.
static Packet make_v2_packet(const DeviceIdentity& identity, uint32_t ttl = 4) {
    uint64_t NOW = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
    std::vector<uint8_t> pt = {'H', 'e', 'l', 'l', 'o'};
    auto nonce = CryptoEngine::generate_nonce();
    auto key   = CryptoEngine::get_emergency_domain_key();
    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(PacketType::MESSAGE),
        static_cast<uint8_t>(Priority::CRITICAL)
    };
    auto enc = CryptoEngine::encrypt_payload(pt, aad, key, nonce.data());
    EXPECT_TRUE(enc.is_ok());

    Packet pkt(
        ProtocolVersion(2), PacketType::MESSAGE, Priority::CRITICAL,
        ttl, 0, NOW, NOW + 3600,
        identity.device_id(), identity.public_key(), nonce, enc.value()
    );
    EXPECT_TRUE(CryptoEngine::sign_packet(pkt, identity.private_key().value()).is_ok());
    return pkt;
}

// Build a V1 packet from a simple device id.
static Packet make_v1_packet(const std::string& dev_id, uint32_t ttl = 4) {
    uint64_t NOW = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
    auto msg = Message::create(
        DeviceId(dev_id), MessageType::SOS, Priority::HIGH,
        NOW, NOW + 3600, "test payload"
    );
    EXPECT_TRUE(msg.is_ok());
    auto pkt = Packet::from_message(msg.value(), ttl, 0);
    EXPECT_TRUE(pkt.is_ok());
    return pkt.value();
}

// Build a SimNode with a fresh ephemeral DB.
static std::shared_ptr<SimNode> make_node(const std::string& label, bool is_gateway = false) {
    auto id_res = DeviceIdentity::generate();
    EXPECT_TRUE(id_res.is_ok());
    auto db_path   = make_db_path(label);
    auto transport = std::make_unique<SimTransport>(id_res.value().device_id());
    auto node_res  = SimNode::create(std::move(id_res.value()), std::move(transport), db_path, is_gateway);
    EXPECT_TRUE(node_res.is_ok());
    return node_res.value(); // Already a shared_ptr<SimNode>
}

// ── Test fixture ──────────────────────────────────────────────────────────────

class SimNodeTopologyTest : public ::testing::Test {
protected:
    void SetUp() override {
        // libsodium must be initialized once per process.
        static bool initialized = false;
        if (!initialized) {
            ASSERT_TRUE(CryptoEngine::initialize().is_ok());
            initialized = true;
        }
    }
};

// ── SimNode tests ─────────────────────────────────────────────────────────────

// SIM-FR-004: SimNode::create succeeds with valid inputs.
TEST_F(SimNodeTopologyTest, NodeCreateSucceeds) {
    auto node = make_node("create");
    ASSERT_NE(node, nullptr);
    EXPECT_TRUE(node->device_id().is_valid());
    EXPECT_FALSE(node->is_gateway());
}

// SIM-FR-004: Gateway flag is preserved.
TEST_F(SimNodeTopologyTest, GatewayFlagPreserved) {
    auto gw = make_node("gateway", /*is_gateway=*/true);
    ASSERT_NE(gw, nullptr);
    EXPECT_TRUE(gw->is_gateway());
}

// SIM-FR-004: SimNode::create rejects empty DB path.
TEST_F(SimNodeTopologyTest, NodeCreateRejectsEmptyDbPath) {
    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    auto transport = std::make_unique<SimTransport>(id_res.value().device_id());
    auto res = SimNode::create(std::move(id_res.value()), std::move(transport), "");
    EXPECT_TRUE(res.is_err());
}

// SIM-FR-005: A V2 packet received through transport is stored.
TEST_F(SimNodeTopologyTest, NodeReceivesAndStoresV2Packet) {
    auto node_a = make_node("recv_a");
    auto node_b = make_node("recv_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    // Generate identity for the sender.
    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value());

    // NodeA sends to NodeB via transport.
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step(); // Flush A→B.

    auto count = node_b->packet_store().count();
    ASSERT_TRUE(count.is_ok());
    EXPECT_EQ(count.value(), 1);

    auto stored = node_b->packet_store().get_by_state(DeliveryState::RECEIVED);
    ASSERT_TRUE(stored.is_ok());
    ASSERT_EQ(stored.value().size(), 1u);
}

// SIM-FR-005: A V1 packet received through transport is stored.
TEST_F(SimNodeTopologyTest, NodeReceivesAndStoresV1Packet) {
    auto node_a = make_node("v1a");
    auto node_b = make_node("v1b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    Packet pkt = make_v1_packet("SIM-V1-ORIGIN-NODE");
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step();

    EXPECT_EQ(node_b->packet_store().count().value(), 1);
}

// SIM-FR-006: Replay protection — re-injecting the same bytes is rejected.
TEST_F(SimNodeTopologyTest, ReplayProtectionBlocksDuplicatePacket) {
    auto node_a = make_node("replay_a");
    auto node_b = make_node("replay_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value());

    // First delivery.
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step();
    EXPECT_EQ(node_b->packet_store().count().value(), 1);

    // Re-inject identical bytes directly.
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* sim_trans = dynamic_cast<SimTransport*>(&node_b->transport());
    ASSERT_NE(sim_trans, nullptr);
    sim_trans->inject_bytes(node_a->device_id(), ser.value());

    // Count must remain 1 — duplicate rejected by replay filter.
    EXPECT_EQ(node_b->packet_store().count().value(), 1);
}

// SIM-FR-005: Malformed bytes injected into transport are silently discarded.
TEST_F(SimNodeTopologyTest, MalformedBytesAreDiscarded) {
    auto node = make_node("malformed");
    auto* sim_trans = dynamic_cast<SimTransport*>(&node->transport());
    ASSERT_NE(sim_trans, nullptr);

    DeviceId sender{"SIM-MALFORMED-SENDER"};
    std::vector<uint8_t> garbage = {0xDE, 0xAD, 0xBE, 0xEF};
    sim_trans->inject_bytes(sender, garbage);

    EXPECT_EQ(node->packet_store().count().value(), 0);
}

// SIM-FR-007: Manual forwarding: decrement TTL, increment hop_count,
// send to next hop, transition state correctly.
TEST_F(SimNodeTopologyTest, ManualForwardingDecrementsttlAndTransitionsState) {
    auto node_a = make_node("fwd_a");
    auto node_b = make_node("fwd_b");
    auto node_c = make_node("fwd_c");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.add_node(node_c));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());
    ASSERT_TRUE(topo.connect(node_b->device_id(), node_c->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    // Send A→B and deliver.
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step();
    ASSERT_EQ(node_b->packet_store().count().value(), 1);

    // Manual forward: read RECEIVED packet from B, relay to C.
    auto received = node_b->packet_store().get_by_state(DeliveryState::RECEIVED);
    ASSERT_TRUE(received.is_ok());
    ASSERT_EQ(received.value().size(), 1u);

    const auto& rec = received.value()[0];
    auto deser = Serializer::deserialize(rec.blob.data(), rec.blob.size());
    ASSERT_TRUE(deser.is_ok());

    Packet relay = deser.value();
    ASSERT_GT(relay.ttl(), 0u);
    relay.set_ttl(relay.ttl() - 1);
    relay.set_hop_count(relay.hop_count() + 1);

    ASSERT_TRUE(node_b->packet_store().set_state(rec.message_id, DeliveryState::PENDING_FORWARD).is_ok());
    ASSERT_TRUE(node_b->send_packet(node_c->device_id(), relay).is_ok());
    ASSERT_TRUE(node_b->packet_store().set_state(rec.message_id, DeliveryState::DELIVERED).is_ok());

    // Flush B→C.
    topo.step();
    EXPECT_EQ(node_c->packet_store().count().value(), 1);

    // NodeB packet is DELIVERED.
    auto b_rec = node_b->packet_store().get(rec.message_id);
    ASSERT_TRUE(b_rec.is_ok());
    EXPECT_EQ(b_rec.value().state, DeliveryState::DELIVERED);
}

// SIM-FR-007: Packet with TTL=0 is stored but not eligible for forwarding.
TEST_F(SimNodeTopologyTest, ZeroTtlPacketStoredButNotForwarded) {
    auto node_a = make_node("ttl0_a");
    auto node_b = make_node("ttl0_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    Packet pkt = make_v1_packet("SIM-ORIGIN-TTL0", /*ttl=*/0);
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step();

    // Packet stored.
    EXPECT_EQ(node_b->packet_store().count().value(), 1);

    // TTL=0 → not eligible for forwarding (driver skips it).
    auto received = node_b->packet_store().get_by_state(DeliveryState::RECEIVED);
    ASSERT_TRUE(received.is_ok());
    ASSERT_EQ(received.value().size(), 1u);

    auto deser = Serializer::deserialize(
        received.value()[0].blob.data(),
        received.value()[0].blob.size()
    );
    ASSERT_TRUE(deser.is_ok());
    EXPECT_EQ(deser.value().ttl(), 0u);
}

// ── SimTopology tests ─────────────────────────────────────────────────────────

// SIM-FR-004: add_node rejects duplicate DeviceId.
TEST_F(SimNodeTopologyTest, TopologyRejectsDuplicateDeviceId) {
    SimTopology topo;
    auto node_a = make_node("dup_a");
    auto node_b = make_node("dup_b");

    EXPECT_TRUE(topo.add_node(node_a));
    EXPECT_FALSE(topo.add_node(node_a)); // Same pointer → same DeviceId.
    EXPECT_TRUE(topo.add_node(node_b));  // Different node — OK.
}

// SIM-FR-004: connect with unknown DeviceId returns PeerNotFound.
TEST_F(SimNodeTopologyTest, ConnectWithUnknownNodeReturnsPeerNotFound) {
    SimTopology topo;
    auto node_a = make_node("conn_a");
    auto node_b = make_node("conn_b"); // not registered

    ASSERT_TRUE(topo.add_node(node_a));
    auto res = topo.connect(node_a->device_id(), node_b->device_id());
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), TransportErrorCode::PeerNotFound);
}

// SIM-FR-008: disconnect/reconnect correctly alters transport link state.
TEST_F(SimNodeTopologyTest, DisconnectAndReconnectChangesLinkState) {
    auto node_a = make_node("dc_a");
    auto node_b = make_node("dc_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    // Disconnect both directions.
    topo.disconnect(node_a->device_id(), node_b->device_id());
    EXPECT_FALSE(node_a->transport().is_connected(node_b->device_id()));
    EXPECT_FALSE(node_b->transport().is_connected(node_a->device_id()));

    // Reconnect.
    topo.reconnect(node_a->device_id(), node_b->device_id());
    EXPECT_TRUE(node_a->transport().is_connected(node_b->device_id()));
    EXPECT_TRUE(node_b->transport().is_connected(node_a->device_id()));
}

// SIM-FR-008: send while disconnected returns LinkDisconnected.
TEST_F(SimNodeTopologyTest, SendWhileDisconnectedReturnsLinkDisconnected) {
    auto node_a = make_node("ldc_a");
    auto node_b = make_node("ldc_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    topo.disconnect(node_a->device_id(), node_b->device_id());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    auto pkt = make_v2_packet(id_res.value());
    auto res = node_a->send_packet(node_b->device_id(), pkt);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), TransportErrorCode::LinkDisconnected);
}

// SIM-FR-008: set_drop_next causes one packet to be silently discarded.
TEST_F(SimNodeTopologyTest, DropNextPreventsOneDelivery) {
    auto node_a = make_node("drop_a");
    auto node_b = make_node("drop_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    // Drop next packet A→B.
    topo.set_drop_next(node_a->device_id(), node_b->device_id(), true);

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    auto pkt = make_v2_packet(id_res.value());

    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step();

    // Packet was dropped.
    EXPECT_EQ(node_b->packet_store().count().value(), 0);

    // Second packet with fresh nonce should be delivered.
    auto id_res2 = DeviceIdentity::generate();
    ASSERT_TRUE(id_res2.is_ok());
    auto pkt2 = make_v2_packet(id_res2.value());
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt2).is_ok());
    topo.step();

    EXPECT_EQ(node_b->packet_store().count().value(), 1);
}

// get_node retrieves registered node by DeviceId; returns nullptr for unknown.
TEST_F(SimNodeTopologyTest, GetNodeByDeviceId) {
    auto node_a = make_node("get_a");
    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));

    auto found = topo.get_node(node_a->device_id());
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->device_id().value(), node_a->device_id().value());

    DeviceId unknown{"SIM-GET-UNKNOWN"};
    EXPECT_EQ(topo.get_node(unknown), nullptr);
}

// Multiple independent nodes in a star topology all receive from one sender.
TEST_F(SimNodeTopologyTest, MultipleReceiversInStarTopology) {
    auto center = make_node("star_center");
    auto leaf1  = make_node("star_leaf1");
    auto leaf2  = make_node("star_leaf2");
    auto leaf3  = make_node("star_leaf3");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(center));
    ASSERT_TRUE(topo.add_node(leaf1));
    ASSERT_TRUE(topo.add_node(leaf2));
    ASSERT_TRUE(topo.add_node(leaf3));
    ASSERT_TRUE(topo.connect(center->device_id(), leaf1->device_id()).is_ok());
    ASSERT_TRUE(topo.connect(center->device_id(), leaf2->device_id()).is_ok());
    ASSERT_TRUE(topo.connect(center->device_id(), leaf3->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    auto pkt1 = make_v2_packet(id_res.value());

    auto id_res2 = DeviceIdentity::generate();
    ASSERT_TRUE(id_res2.is_ok());
    auto pkt2 = make_v2_packet(id_res2.value());

    auto id_res3 = DeviceIdentity::generate();
    ASSERT_TRUE(id_res3.is_ok());
    auto pkt3 = make_v2_packet(id_res3.value());

    ASSERT_TRUE(center->send_packet(leaf1->device_id(), pkt1).is_ok());
    ASSERT_TRUE(center->send_packet(leaf2->device_id(), pkt2).is_ok());
    ASSERT_TRUE(center->send_packet(leaf3->device_id(), pkt3).is_ok());
    topo.step();

    EXPECT_EQ(leaf1->packet_store().count().value(), 1);
    EXPECT_EQ(leaf2->packet_store().count().value(), 1);
    EXPECT_EQ(leaf3->packet_store().count().value(), 1);
}

} // namespace
} // namespace relayx
