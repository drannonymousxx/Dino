// test_sim_transport.cpp — Unit tests for Phase 4 SimTransport
// Covers: delivery, queue limits, disconnection, drop-next, peer-not-found.
// SIM-FR-001 through SIM-FR-003.

#include <gtest/gtest.h>

#include "../../simulator/SimTransport.hpp"
#include "relayx/common/DeviceId.hpp"

#include <vector>
#include <cstdint>

namespace relayx {
namespace {

// Build a trivial byte sequence for testing.
static std::vector<uint8_t> make_bytes(uint8_t fill, std::size_t count = 8) {
    return std::vector<uint8_t>(count, fill);
}

// ── SimTransport unit tests ────────────────────────────────────────────────────

class SimTransportTest : public ::testing::Test {
protected:
    DeviceId id_a_{"SIM-TRANSPORT-NODE-A"};
    DeviceId id_b_{"SIM-TRANSPORT-NODE-B"};

    SimTransport trans_a_{id_a_};
    SimTransport trans_b_{id_b_};

    void SetUp() override {
        // Wire A↔B bidirectionally.
        trans_a_.add_peer(id_b_, &trans_b_);
        trans_b_.add_peer(id_a_, &trans_a_);
    }
};

// SIM-FR-001: send + flush delivers bytes to peer callback.
TEST_F(SimTransportTest, SendAndFlushDeliversBytes) {
    std::vector<uint8_t> received;
    DeviceId from;

    trans_b_.set_receive_callback([&](const DeviceId& peer, const std::vector<uint8_t>& bytes) {
        from    = peer;
        received = bytes;
    });

    auto payload = make_bytes(0xAB);
    ASSERT_TRUE(trans_a_.send(id_b_, payload).is_ok());
    trans_a_.flush_all();

    EXPECT_EQ(received, payload);
    EXPECT_EQ(from.value(), id_a_.value());
}

// SIM-FR-001: send to unregistered peer returns PeerNotFound.
TEST_F(SimTransportTest, SendToUnknownPeerReturnsPeerNotFound) {
    DeviceId unknown{"SIM-UNKNOWN-NODE"};
    auto res = trans_a_.send(unknown, make_bytes(0x01));
    ASSERT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), TransportErrorCode::PeerNotFound);
}

// SIM-FR-002: set_connected(false) → send returns LinkDisconnected.
TEST_F(SimTransportTest, SendToDisconnectedPeerReturnsLinkDisconnected) {
    trans_a_.set_connected(id_b_, false);
    auto res = trans_a_.send(id_b_, make_bytes(0x02));
    ASSERT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), TransportErrorCode::LinkDisconnected);
}

// SIM-FR-002: queued bytes survive disconnect and are delivered on reconnect.
TEST_F(SimTransportTest, DisconnectRetainsQueuedBytes) {
    // Queue one packet before disconnect.
    auto payload = make_bytes(0xCC);
    ASSERT_TRUE(trans_a_.send(id_b_, payload).is_ok());

    // Disconnect A→B.
    trans_a_.set_connected(id_b_, false);

    // Send while disconnected — rejected.
    EXPECT_TRUE(trans_a_.send(id_b_, make_bytes(0xDD)).is_err());

    // Reconnect and flush — the already-queued packet should be delivered.
    std::vector<uint8_t> received;
    trans_b_.set_receive_callback([&](const DeviceId&, const std::vector<uint8_t>& b) {
        received = b;
    });
    trans_a_.set_connected(id_b_, true);
    trans_a_.flush_all();

    EXPECT_EQ(received, payload);
}

// SIM-FR-002: is_connected returns correct state.
TEST_F(SimTransportTest, IsConnectedReflectsLinkState) {
    EXPECT_TRUE(trans_a_.is_connected(id_b_));
    trans_a_.set_connected(id_b_, false);
    EXPECT_FALSE(trans_a_.is_connected(id_b_));
    trans_a_.set_connected(id_b_, true);
    EXPECT_TRUE(trans_a_.is_connected(id_b_));
}

// SIM-FR-002: is_connected returns false for unknown peer.
TEST_F(SimTransportTest, IsConnectedFalseForUnknownPeer) {
    EXPECT_FALSE(trans_a_.is_connected(DeviceId{"SIM-NOBODY"}));
}

// SIM-FR-003: queue overflow returns QueueFull.
TEST_F(SimTransportTest, QueueFullReturnedWhenDepthExceeded) {
    auto payload = make_bytes(0x55);
    // Fill to capacity.
    for (std::size_t i = 0; i < SIM_MAX_QUEUE_DEPTH; ++i) {
        ASSERT_TRUE(trans_a_.send(id_b_, payload).is_ok()) << "Failed at i=" << i;
    }
    // One more should be rejected.
    auto res = trans_a_.send(id_b_, payload);
    ASSERT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), TransportErrorCode::QueueFull);
}

// SIM-FR-003: flush_peer drains only the targeted peer's queue.
TEST_F(SimTransportTest, FlushPeerDrainsOnlyTargetedQueue) {
    DeviceId id_c{"SIM-TRANSPORT-NODE-C"};
    SimTransport trans_c{id_c};
    trans_a_.add_peer(id_c, &trans_c);
    trans_c.add_peer(id_a_, &trans_a_);

    int b_count = 0, c_count = 0;
    trans_b_.set_receive_callback([&](const DeviceId&, const std::vector<uint8_t>&) { ++b_count; });
    trans_c.set_receive_callback([&](const DeviceId&, const std::vector<uint8_t>&) { ++c_count; });

    ASSERT_TRUE(trans_a_.send(id_b_, make_bytes(0x01)).is_ok());
    ASSERT_TRUE(trans_a_.send(id_c, make_bytes(0x02)).is_ok());

    // Only flush A→B.
    trans_a_.flush_peer(id_b_);
    EXPECT_EQ(b_count, 1);
    EXPECT_EQ(c_count, 0); // C not yet flushed.

    trans_a_.flush_peer(id_c);
    EXPECT_EQ(c_count, 1);
}

// drop_next silently discards next send, returns OK, resets flag.
TEST_F(SimTransportTest, DropNextSilentlyDiscardsSinglePacket) {
    trans_a_.set_drop_next(id_b_, true);

    // Dropped packet — returns OK but nothing queued.
    ASSERT_TRUE(trans_a_.send(id_b_, make_bytes(0xAA)).is_ok());

    int delivered = 0;
    trans_b_.set_receive_callback([&](const DeviceId&, const std::vector<uint8_t>&) { ++delivered; });
    trans_a_.flush_all();
    EXPECT_EQ(delivered, 0); // Nothing arrived.

    // Second send — flag reset, should be delivered.
    ASSERT_TRUE(trans_a_.send(id_b_, make_bytes(0xBB)).is_ok());
    trans_a_.flush_all();
    EXPECT_EQ(delivered, 1);
}

// inject_bytes bypasses the queue and fires callback directly.
TEST_F(SimTransportTest, InjectBypassesQueue) {
    bool called = false;
    DeviceId from;
    trans_a_.set_receive_callback([&](const DeviceId& peer, const std::vector<uint8_t>&) {
        called = true;
        from   = peer;
    });

    trans_a_.inject_bytes(id_b_, make_bytes(0xFF));
    EXPECT_TRUE(called);
    EXPECT_EQ(from.value(), id_b_.value());
}

// Multiple sends fill only the directed queue; the reverse direction is independent.
TEST_F(SimTransportTest, DirectedQueuesAreIndependent) {
    // Fill A→B to capacity.
    for (std::size_t i = 0; i < SIM_MAX_QUEUE_DEPTH; ++i) {
        ASSERT_TRUE(trans_a_.send(id_b_, make_bytes(0x01)).is_ok());
    }
    // B→A should still accept packets (independent queue).
    EXPECT_TRUE(trans_b_.send(id_a_, make_bytes(0x02)).is_ok());
}

} // namespace
} // namespace relayx
