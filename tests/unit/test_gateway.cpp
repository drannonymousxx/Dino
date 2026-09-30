// test_gateway.cpp — Phase 6 unit tests for GatewaySync and gateway state machine.
// Uses in-process MockGatewayBackend (no real HTTP connections needed).
// Covers: GWY-FR-001 through GWY-FR-008.

#include <gtest/gtest.h>

#include "../../gateway/IGatewayBackend.hpp"
#include "../../gateway/GatewaySync.hpp"

#include "relayx/storage/IPacketStore.hpp"
#include "relayx/storage/SqliteStore.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/common/ProtocolVersion.hpp"

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace relayx {
namespace gateway {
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
    static const auto seed = static_cast<uint32_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);
    auto tmp = std::filesystem::temp_directory_path()
               / ("gwy_test_" + label + "_"
                  + std::to_string(seed) + "_"
                  + std::to_string(++counter) + ".db");
    return tmp.string();
}

static SqliteStore open_store(const std::string& label) {
    auto res = SqliteStore::open(make_db_path(label));
    if (res.is_err()) throw std::runtime_error("Cannot open store: " + label);
    return std::move(res.value());
}

static Packet make_v2_packet(const DeviceIdentity& id, uint32_t ttl = 3) {
    uint64_t NOW = now_epoch();
    std::vector<uint8_t> pt = {'G', 'W', 'Y'};
    auto nonce = CryptoEngine::generate_nonce();
    auto key   = CryptoEngine::get_emergency_domain_key();
    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(PacketType::MESSAGE),
        static_cast<uint8_t>(Priority::CRITICAL)
    };
    auto enc = CryptoEngine::encrypt_payload(pt, aad, key, nonce.data());
    Packet pkt(
        ProtocolVersion(2), PacketType::MESSAGE, Priority::CRITICAL,
        ttl, 0, NOW, NOW + 3600,
        id.device_id(), id.public_key(), nonce, enc.value()
    );
    CryptoEngine::sign_packet(pkt, id.private_key().value());
    return pkt;
}

static std::string insert_packet(SqliteStore& store, const Packet& pkt, const std::string& msg_id) {
    auto ser = Serializer::serialize(pkt);
    store.insert(msg_id, pkt, ser.value(), now_epoch());
    return msg_id;
}

// ── MockGatewayBackend ───────────────────────────────────────────────────────

// Configurable mock — each call returns the configured result.
class MockGatewayBackend final : public IGatewayBackend {
public:
    // Default result for all calls.
    SubmitResult default_result = SubmitResult::OK;

    // Override result for a specific message_id (takes priority over default).
    std::map<std::string, SubmitResult> overrides;

    // Track submitted message_ids in order.
    std::vector<std::string> submitted;

    SubmitResult submit(const SubmitRequest& req) override {
        submitted.push_back(req.message_id);
        auto it = overrides.find(req.message_id);
        if (it != overrides.end()) return it->second;
        return default_result;
    }

    const char* name() const noexcept override { return "MockGatewayBackend"; }
};

// ── Fixture ──────────────────────────────────────────────────────────────────

class GatewayTest : public ::testing::Test {
protected:
    void SetUp() override {
        static bool init = false;
        if (!init) { CryptoEngine::initialize(); init = true; }
        id_res_ = DeviceIdentity::generate();
        ASSERT_TRUE(id_res_.is_ok());
    }

    Result<DeviceIdentity, PacketErrorCode> id_res_{PacketErrorCode::OK};
};

// ── GWY-FR-001: Valid submission → DELIVERED ────────────────────────────────

TEST_F(GatewayTest, ValidSubmitTransitionsToDelivered) {
    auto store = open_store("valid");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::OK;

    Packet pkt = make_v2_packet(id_res_.value());
    std::string mid = "msg-valid-001";
    insert_packet(store, pkt, mid);
    ASSERT_EQ(store.count().value(), 1);

    GatewaySync sync(store, backend);
    auto stats = sync.sync_once(now_epoch() - 1); // current_time in past → not expired

    EXPECT_EQ(stats.acked, 1);
    EXPECT_EQ(stats.submitted, 1);
    EXPECT_EQ(backend.submitted.size(), 1u);
    EXPECT_EQ(backend.submitted[0], mid);

    // Packet must be DELIVERED.
    auto delivered = store.get_by_state(DeliveryState::DELIVERED);
    ASSERT_TRUE(delivered.is_ok());
    EXPECT_EQ(delivered.value().size(), 1u);

    // No RECEIVED or PENDING_FORWARD remaining.
    EXPECT_EQ(store.get_by_state(DeliveryState::RECEIVED).value().size(), 0u);
    EXPECT_EQ(store.get_by_state(DeliveryState::PENDING_FORWARD).value().size(), 0u);
}

// ── GWY-FR-002: Duplicate response → DELIVERED (idempotent) ────────────────

TEST_F(GatewayTest, DuplicateResponseTransitionsToDelivered) {
    auto store = open_store("dup");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::Duplicate;

    Packet pkt = make_v2_packet(id_res_.value());
    insert_packet(store, pkt, "msg-dup-001");

    GatewaySync sync(store, backend);
    auto stats = sync.sync_once(now_epoch() - 1);

    EXPECT_EQ(stats.acked, 1);   // Duplicate counts as acked.
    EXPECT_EQ(stats.submitted, 1);

    auto delivered = store.get_by_state(DeliveryState::DELIVERED);
    EXPECT_EQ(delivered.value().size(), 1u);
}

// ── GWY-FR-003: Rejected → DELIVERED (do not retry bad packets) ────────────

TEST_F(GatewayTest, RejectedPacketMarkedDeliveredNotRetried) {
    auto store = open_store("rej");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::Rejected;

    Packet pkt = make_v2_packet(id_res_.value());
    insert_packet(store, pkt, "msg-rej-001");

    GatewaySync sync(store, backend);
    auto stats = sync.sync_once(now_epoch() - 1);

    EXPECT_EQ(stats.rejected, 1);
    EXPECT_EQ(stats.acked, 0);

    // Packet must not stay in RECEIVED or PENDING_FORWARD.
    auto delivered = store.get_by_state(DeliveryState::DELIVERED);
    EXPECT_EQ(delivered.value().size(), 1u);
}

// ── GWY-FR-004: Unavailable → PENDING_FORWARD, retained for retry ──────────

TEST_F(GatewayTest, UnavailableLeavesPendingForwardForRetry) {
    auto store = open_store("unavail");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::Unavailable;

    Packet pkt = make_v2_packet(id_res_.value());
    insert_packet(store, pkt, "msg-unavail-001");

    GatewaySync sync(store, backend);
    auto stats = sync.sync_once(now_epoch() - 1);

    EXPECT_EQ(stats.unavailable, 1);
    EXPECT_EQ(stats.acked, 0);

    // Packet must be in PENDING_FORWARD — not lost.
    auto pending = store.get_by_state(DeliveryState::PENDING_FORWARD);
    EXPECT_EQ(pending.value().size(), 1u);

    // No DELIVERED.
    EXPECT_EQ(store.get_by_state(DeliveryState::DELIVERED).value().size(), 0u);
}

// ── GWY-FR-005: Retry pending after connectivity returns ───────────────────

TEST_F(GatewayTest, RetryPendingAfterConnectivityRestored) {
    auto store = open_store("retry");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::Unavailable;

    Packet pkt = make_v2_packet(id_res_.value());
    insert_packet(store, pkt, "msg-retry-001");

    GatewaySync sync(store, backend);

    // First attempt: Unavailable.
    sync.sync_once(now_epoch() - 1);
    EXPECT_EQ(store.get_by_state(DeliveryState::PENDING_FORWARD).value().size(), 1u);

    // Backend recovers.
    backend.default_result = SubmitResult::OK;

    // Retry.
    auto stats = sync.sync_retry_pending(now_epoch() - 1);
    EXPECT_EQ(stats.acked, 1);

    auto delivered = store.get_by_state(DeliveryState::DELIVERED);
    EXPECT_EQ(delivered.value().size(), 1u);
}

// ── GWY-FR-006: Expired packets are skipped ───────────────────────────────

TEST_F(GatewayTest, ExpiredPacketSkippedDuringSync) {
    auto store = open_store("exp");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::OK;

    // Create a packet that is already expired.
    auto id_res = DeviceIdentity::generate();
    ASSERT_TRUE(id_res.is_ok());
    uint64_t past = 1000ULL;
    std::vector<uint8_t> pt = {'E', 'X', 'P'};
    auto nonce = CryptoEngine::generate_nonce();
    auto key   = CryptoEngine::get_emergency_domain_key();
    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(PacketType::MESSAGE),
        static_cast<uint8_t>(Priority::NORMAL)
    };
    auto enc = CryptoEngine::encrypt_payload(pt, aad, key, nonce.data());
    Packet expired_pkt(
        ProtocolVersion(2), PacketType::MESSAGE, Priority::NORMAL,
        3, 0, past, past + 1,
        id_res.value().device_id(), id_res.value().public_key(), nonce, enc.value()
    );
    CryptoEngine::sign_packet(expired_pkt, id_res.value().private_key().value());
    auto ser = Serializer::serialize(expired_pkt);

    static int ec = 0;
    std::string mid = "msg-exp-" + std::to_string(++ec) + "-" + std::to_string(now_epoch());
    store.insert(mid, expired_pkt, ser.value(), now_epoch());

    GatewaySync sync(store, backend);
    // Use current_time = now (> expires_at = past+1) → packet is expired.
    auto stats = sync.sync_once(now_epoch());

    EXPECT_EQ(stats.skipped, 1);
    EXPECT_EQ(stats.submitted, 0);
    EXPECT_EQ(backend.submitted.size(), 0u);
}

// ── GWY-FR-007: Multiple packets synced in one call ────────────────────────

TEST_F(GatewayTest, MultiplePacketsSyncedInOneCall) {
    auto store = open_store("multi");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::OK;

    for (int i = 0; i < 3; ++i) {
        auto id_res = DeviceIdentity::generate();
        ASSERT_TRUE(id_res.is_ok());
        Packet pkt = make_v2_packet(id_res.value());
        insert_packet(store, pkt, "msg-multi-00" + std::to_string(i));
    }

    GatewaySync sync(store, backend);
    auto stats = sync.sync_once(now_epoch() - 1);

    EXPECT_EQ(stats.acked, 3);
    EXPECT_EQ(stats.submitted, 3);
    EXPECT_EQ(backend.submitted.size(), 3u);
    EXPECT_EQ(store.get_by_state(DeliveryState::DELIVERED).value().size(), 3u);
}

// ── GWY-FR-008: PENDING_FORWARD from prior crash is retried ────────────────

TEST_F(GatewayTest, PendingForwardFromPriorCrashIsRetried) {
    auto store = open_store("crash");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::OK;

    Packet pkt = make_v2_packet(id_res_.value());
    std::string mid = "msg-crash-001";
    insert_packet(store, pkt, mid);

    // Simulate a "crash" by manually advancing to PENDING_FORWARD.
    store.set_state(mid, DeliveryState::PENDING_FORWARD);

    GatewaySync sync(store, backend);
    // sync_once starts from RECEIVED — the packet is in PENDING_FORWARD so
    // sync_retry_pending() must be used.
    auto stats = sync.sync_retry_pending(now_epoch() - 1);

    EXPECT_EQ(stats.acked, 1);
    auto delivered = store.get_by_state(DeliveryState::DELIVERED);
    EXPECT_EQ(delivered.value().size(), 1u);
}

// ── GWY-FR-001: Mixed results in one sync_once() call ──────────────────────

TEST_F(GatewayTest, MixedResultsSingleSyncCall) {
    auto store = open_store("mixed");
    MockGatewayBackend backend;
    backend.default_result = SubmitResult::OK;
    backend.overrides["msg-mix-002"] = SubmitResult::Unavailable;
    backend.overrides["msg-mix-003"] = SubmitResult::Duplicate;

    for (int i = 1; i <= 3; ++i) {
        auto id_res = DeviceIdentity::generate();
        ASSERT_TRUE(id_res.is_ok());
        Packet pkt = make_v2_packet(id_res.value());
        insert_packet(store, pkt, "msg-mix-00" + std::to_string(i));
    }

    GatewaySync sync(store, backend);
    auto stats = sync.sync_once(now_epoch() - 1);

    EXPECT_EQ(stats.submitted, 3);
    EXPECT_EQ(stats.acked, 2);      // msg-001 (OK) + msg-003 (Duplicate)
    EXPECT_EQ(stats.unavailable, 1); // msg-002

    // msg-002 must be in PENDING_FORWARD.
    auto pending = store.get_by_state(DeliveryState::PENDING_FORWARD);
    ASSERT_EQ(pending.value().size(), 1u);
    EXPECT_EQ(pending.value()[0].message_id, "msg-mix-002");
}

} // namespace
} // namespace gateway
} // namespace relayx
