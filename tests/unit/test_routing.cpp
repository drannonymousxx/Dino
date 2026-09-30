// test_routing.cpp — Phase 5 unit tests for Router and SimTopology::route_step().
// Covers: RTE-FR-001 through RTE-FR-006.
// SIM-FR-001..008 (Phase 4) are not re-tested here.

#include <gtest/gtest.h>

#include "../../simulator/Router.hpp"
#include "../../simulator/SimNode.hpp"
#include "../../simulator/SimTopology.hpp"
#include "../../simulator/SimTransport.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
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

// ── Helpers ───────────────────────────────────────────────────────────────────

static uint64_t now_epoch() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
}

static std::string make_db_path(const std::string& label) {
    static int counter = 0;
    // Per-process seed prevents leftover DB files from a prior run contaminating state.
    static const auto seed = static_cast<uint32_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);
    auto tmp = std::filesystem::temp_directory_path()
               / ("rte_test_" + label + "_"
                  + std::to_string(seed) + "_"
                  + std::to_string(++counter) + ".db");
    return tmp.string();
}

static Packet make_v2_packet(const DeviceIdentity& identity, uint32_t ttl = 4) {
    uint64_t NOW = now_epoch();
    std::vector<uint8_t> pt = {'R', 'T', 'E'};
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

static std::shared_ptr<SimNode> make_node(const std::string& label,
                                          bool is_gateway = false) {
    auto id_res = DeviceIdentity::generate();
    EXPECT_TRUE(id_res.is_ok());
    auto db_path   = make_db_path(label);
    auto transport = std::make_unique<SimTransport>(id_res.value().device_id());
    auto node_res  = SimNode::create(
        std::move(id_res.value()), std::move(transport), db_path, is_gateway);
    EXPECT_TRUE(node_res.is_ok());
    return node_res.value();
}

// ── Fixture ───────────────────────────────────────────────────────────────────

class RoutingTest : public ::testing::Test {
protected:
    void SetUp() override {
        static bool initialized = false;
        if (!initialized) {
            ASSERT_TRUE(CryptoEngine::initialize().is_ok());
            initialized = true;
        }
    }
};

// ── RTE-FR-001: route_step() automatically forwards RECEIVED packets ──────────

TEST_F(RoutingTest, RouteStepAutoForwardsReceivedPacket) {
    auto node_a = make_node("auto_a");
    auto node_b = make_node("auto_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    // Deliver pkt into node_a's store via manual send from an external node.
    // Simplest approach: use inject_bytes on node_a's transport.
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* trans_a = dynamic_cast<SimTransport*>(&node_a->transport());
    ASSERT_NE(trans_a, nullptr);

    DeviceId external{"EXT-SENDER-ROUTETEST"};
    trans_a->inject_bytes(external, ser.value());
    ASSERT_EQ(node_a->packet_store().count().value(), 1);

    // route_step() should: Router forwards A→B, step() flushes queue.
    topo.route_step();

    // node_b should now have the packet.
    EXPECT_EQ(node_b->packet_store().count().value(), 1);

    // node_a's packet should be DELIVERED (forwarded to at least one peer).
    auto by_state = node_a->packet_store().get_by_state(DeliveryState::DELIVERED);
    ASSERT_TRUE(by_state.is_ok());
    EXPECT_EQ(by_state.value().size(), 1u);
}

// ── RTE-FR-001: TTL is decremented at each forwarding hop ─────────────────────

TEST_F(RoutingTest, TtlDecrementedPerHop) {
    auto node_a = make_node("ttl_a");
    auto node_b = make_node("ttl_b");
    auto node_c = make_node("ttl_c");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.add_node(node_c));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());
    ASSERT_TRUE(topo.connect(node_b->device_id(), node_c->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    // Inject into node_a.
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* trans_a = dynamic_cast<SimTransport*>(&node_a->transport());
    ASSERT_NE(trans_a, nullptr);
    trans_a->inject_bytes(DeviceId{"EXT-TTL"}, ser.value());
    ASSERT_EQ(node_a->packet_store().count().value(), 1);

    // Hop 1: A → B (TTL: 2 → 1).
    topo.route_step();
    ASSERT_EQ(node_b->packet_store().count().value(), 1);

    // Verify node_b received a packet with TTL=1.
    auto b_stored = node_b->packet_store().get_by_state(DeliveryState::RECEIVED);
    ASSERT_TRUE(b_stored.is_ok());
    ASSERT_EQ(b_stored.value().size(), 1u);
    auto b_pkt = Serializer::deserialize(
        b_stored.value()[0].blob.data(), b_stored.value()[0].blob.size());
    ASSERT_TRUE(b_pkt.is_ok());
    EXPECT_EQ(b_pkt.value().ttl(), 1u);
    EXPECT_EQ(b_pkt.value().hop_count(), 1u);

    // Hop 2: B → C (TTL: 1 → 0).
    topo.route_step();
    ASSERT_EQ(node_c->packet_store().count().value(), 1);

    auto c_stored = node_c->packet_store().get_by_state(DeliveryState::RECEIVED);
    ASSERT_TRUE(c_stored.is_ok());
    auto c_pkt = Serializer::deserialize(
        c_stored.value()[0].blob.data(), c_stored.value()[0].blob.size());
    ASSERT_TRUE(c_pkt.is_ok());
    EXPECT_EQ(c_pkt.value().ttl(), 0u);
    EXPECT_EQ(c_pkt.value().hop_count(), 2u);
}

// ── RTE-FR-002: TTL==0 packets are stored but not forwarded ───────────────────

TEST_F(RoutingTest, ZeroTtlPacketNotForwarded) {
    auto node_a = make_node("zero_a");
    auto node_b = make_node("zero_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/0);

    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* trans_a = dynamic_cast<SimTransport*>(&node_a->transport());
    ASSERT_NE(trans_a, nullptr);
    trans_a->inject_bytes(DeviceId{"EXT-ZERO"}, ser.value());
    ASSERT_EQ(node_a->packet_store().count().value(), 1);

    topo.route_step();

    // node_b should NOT have received anything.
    EXPECT_EQ(node_b->packet_store().count().value(), 0);

    // node_a still has the packet in RECEIVED (not forwarded).
    auto received = node_a->packet_store().get_by_state(DeliveryState::RECEIVED);
    ASSERT_TRUE(received.is_ok());
    EXPECT_EQ(received.value().size(), 1u);
}

// ── RTE-FR-003: Duplicate packets at receiving node are rejected by replay filter

TEST_F(RoutingTest, DuplicatePacketNotStoredAtReceiver) {
    auto node_a = make_node("dup_a");
    auto node_b = make_node("dup_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    // First delivery via manual send.
    ASSERT_TRUE(node_a->send_packet(node_b->device_id(), pkt).is_ok());
    topo.step();
    EXPECT_EQ(node_b->packet_store().count().value(), 1);

    // Re-inject the same serialized bytes directly into node_b's transport.
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* trans_b = dynamic_cast<SimTransport*>(&node_b->transport());
    ASSERT_NE(trans_b, nullptr);
    trans_b->inject_bytes(node_a->device_id(), ser.value());

    // Count must remain 1 (replay filter blocks duplicate).
    EXPECT_EQ(node_b->packet_store().count().value(), 1);
}

// ── RTE-FR-004: Link failure — packet stays PENDING_FORWARD for retry ─────────

TEST_F(RoutingTest, DisconnectedLinkLeavesPendingForwardForRetry) {
    auto node_a = make_node("retry_a");
    auto node_b = make_node("retry_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    // Inject packet into node_a's store.
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* trans_a = dynamic_cast<SimTransport*>(&node_a->transport());
    trans_a->inject_bytes(DeviceId{"EXT-RETRY"}, ser.value());
    ASSERT_EQ(node_a->packet_store().count().value(), 1);

    // Disconnect A—B before route_step.
    topo.disconnect(node_a->device_id(), node_b->device_id());

    // route_step() tries to forward but all peers are disconnected.
    topo.route_step();

    // node_b received nothing.
    EXPECT_EQ(node_b->packet_store().count().value(), 0);

    // node_a packet is in PENDING_FORWARD (not lost).
    auto pending = node_a->packet_store().get_by_state(DeliveryState::PENDING_FORWARD);
    ASSERT_TRUE(pending.is_ok());
    EXPECT_EQ(pending.value().size(), 1u);

    // Reconnect and retry.
    topo.reconnect(node_a->device_id(), node_b->device_id());
    topo.route_step(/*retry_pending=*/true);
    topo.step(); // additional flush just in case

    // node_b should now have the packet.
    EXPECT_EQ(node_b->packet_store().count().value(), 1);
}

// ── RTE-FR-005: Expired packet is skipped during forwarding ───────────────────

TEST_F(RoutingTest, ExpiredPacketSkippedDuringForwarding) {
    auto node_a = make_node("exp_a");
    auto node_b = make_node("exp_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    // Build a packet that is already expired (expires_at in the past).
    // Use a V1 packet via a crafted DeviceId.
    uint64_t past = 1000ULL; // Far in the past epoch.
    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());

    // Manually store an expired blob in node_a's store by constructing a packet
    // with expires_at in the past and inserting it directly (bypassing the
    // inbound pipeline which would reject it as expired).
    std::vector<uint8_t> pt = {'E', 'X', 'P'};
    auto nonce = CryptoEngine::generate_nonce();
    auto key   = CryptoEngine::get_emergency_domain_key();
    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(PacketType::MESSAGE),
        static_cast<uint8_t>(Priority::NORMAL)
    };
    auto enc = CryptoEngine::encrypt_payload(pt, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());
    Packet expired_pkt(
        ProtocolVersion(2), PacketType::MESSAGE, Priority::NORMAL,
        /*ttl=*/3, /*hop_count=*/0,
        past, past + 1,   // created_at=past, expires_at=past+1 (already expired)
        id_res.value().device_id(), id_res.value().public_key(), nonce, enc.value()
    );
    ASSERT_TRUE(CryptoEngine::sign_packet(expired_pkt,
                    id_res.value().private_key().value()).is_ok());

    auto ser = Serializer::serialize(expired_pkt);
    ASSERT_TRUE(ser.is_ok());
    // Use a unique replay_id per test run to avoid DuplicateEntry from a prior run.
    static int exp_counter = 0;
    std::string replay_id = "v2:expire-test-" + std::to_string(++exp_counter)
                            + "-" + std::to_string(now_epoch());
    auto insert_res = node_a->packet_store().insert(
        replay_id, expired_pkt, ser.value(), now_epoch());
    ASSERT_TRUE(insert_res.is_ok());

    // route_step() should skip the expired packet.
    topo.route_step();
    EXPECT_EQ(node_b->packet_store().count().value(), 0);
}

// ── RTE-FR-006: Gateway sync — acknowledge transitions packets to DELIVERED ────

TEST_F(RoutingTest, GatewayAcknowledgeTransitionsToDelivered) {
    auto gateway = make_node("gw_sync", /*is_gateway=*/true);
    ASSERT_NE(gateway, nullptr);
    ASSERT_TRUE(gateway->is_gateway());

    // Add a packet to the gateway via direct inject.
    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    auto* trans = dynamic_cast<SimTransport*>(&gateway->transport());
    ASSERT_NE(trans, nullptr);
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    trans->inject_bytes(DeviceId{"EXT-GW"}, ser.value());
    ASSERT_EQ(gateway->packet_store().count().value(), 1);

    // pending_sync() should list the packet.
    auto pending = RouterGatewaySync::pending_sync(*gateway);
    ASSERT_EQ(pending.size(), 1u);

    // acknowledge() simulates backend ack.
    int acked = RouterGatewaySync::acknowledge(*gateway, pending);
    EXPECT_EQ(acked, 1);

    // Packet must now be DELIVERED.
    auto delivered = gateway->packet_store().get_by_state(DeliveryState::DELIVERED);
    ASSERT_TRUE(delivered.is_ok());
    EXPECT_EQ(delivered.value().size(), 1u);

    // No more pending.
    auto after = RouterGatewaySync::pending_sync(*gateway);
    EXPECT_TRUE(after.empty());
}

// ── RTE-FR-006: Double-acknowledge is idempotent ───────────────────────────────

TEST_F(RoutingTest, DoubleAcknowledgeIsIdempotent) {
    auto gateway = make_node("gw_idem", /*is_gateway=*/true);

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/1);

    auto* trans = dynamic_cast<SimTransport*>(&gateway->transport());
    ASSERT_NE(trans, nullptr);
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    trans->inject_bytes(DeviceId{"EXT-IDEM"}, ser.value());

    auto pending = RouterGatewaySync::pending_sync(*gateway);
    ASSERT_EQ(pending.size(), 1u);

    EXPECT_EQ(RouterGatewaySync::acknowledge(*gateway, pending), 1);
    // Second ack — already DELIVERED, should return 0 (no-op).
    EXPECT_EQ(RouterGatewaySync::acknowledge(*gateway, pending), 0);
}

// ── RTE-FR-001: route_step() handles multi-hop chain end-to-end ───────────────

TEST_F(RoutingTest, MultiHopChainEndToEnd) {
    auto node_a  = make_node("chain_a");
    auto node_b  = make_node("chain_b");
    auto gateway = make_node("chain_gw", /*is_gateway=*/true);

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.add_node(gateway));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());
    ASSERT_TRUE(topo.connect(node_b->device_id(), gateway->device_id()).is_ok());

    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);

    // Inject into node_a.
    auto ser = Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok());
    auto* trans_a = dynamic_cast<SimTransport*>(&node_a->transport());
    trans_a->inject_bytes(DeviceId{"EXT-CHAIN"}, ser.value());
    ASSERT_EQ(node_a->packet_store().count().value(), 1);

    // Hop 1: A → B.
    topo.route_step();
    EXPECT_EQ(node_b->packet_store().count().value(), 1);

    // Hop 2: B → Gateway.
    topo.route_step();
    EXPECT_EQ(gateway->packet_store().count().value(), 1);

    // Gateway acknowledges.
    auto pending = RouterGatewaySync::pending_sync(*gateway);
    EXPECT_EQ(pending.size(), 1u);
    EXPECT_EQ(RouterGatewaySync::acknowledge(*gateway, pending), 1);

    auto delivered = gateway->packet_store().get_by_state(DeliveryState::DELIVERED);
    EXPECT_EQ(delivered.value().size(), 1u);
}

// ── RTE-FR-001: Multiple packets forwarded in one route_step() ────────────────

TEST_F(RoutingTest, MultiplePacketsForwardedInOneStep) {
    auto node_a = make_node("multi_a");
    auto node_b = make_node("multi_b");

    SimTopology topo;
    ASSERT_TRUE(topo.add_node(node_a));
    ASSERT_TRUE(topo.add_node(node_b));
    ASSERT_TRUE(topo.connect(node_a->device_id(), node_b->device_id()).is_ok());

    auto* trans_a = dynamic_cast<SimTransport*>(&node_a->transport());
    ASSERT_NE(trans_a, nullptr);

    // Inject 3 distinct packets into node_a.
    for (int i = 0; i < 3; ++i) {
        auto id_res = DeviceIdentity::generate();
        ASSERT_TRUE(id_res.is_ok());
        Packet pkt = make_v2_packet(id_res.value(), /*ttl=*/2);
        auto ser = Serializer::serialize(pkt);
        ASSERT_TRUE(ser.is_ok());
        trans_a->inject_bytes(DeviceId{"EXT-MULTI"}, ser.value());
    }
    ASSERT_EQ(node_a->packet_store().count().value(), 3);

    topo.route_step();

    EXPECT_EQ(node_b->packet_store().count().value(), 3);

    // All 3 forwarded — node_a's packets are DELIVERED.
    auto delivered = node_a->packet_store().get_by_state(DeliveryState::DELIVERED);
    EXPECT_EQ(delivered.value().size(), 3u);
}

} // namespace
} // namespace relayx
