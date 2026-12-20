// test_android_bridge.cpp — Phase 8 unit tests for Android C++ bridge.
// Covers: AND-FR-001 through AND-FR-006.

#include <gtest/gtest.h>

#include "AndroidNodeBridge.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"

#include <chrono>
#include <filesystem>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>

namespace relayx {
namespace android {
namespace {

static std::string make_db_path(const std::string& label) {
    static int counter = 0;
    static const auto seed = static_cast<uint32_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);
    auto tmp = std::filesystem::temp_directory_path()
               / ("and_test_" + label + "_"
                  + std::to_string(seed) + "_"
                  + std::to_string(++counter) + ".db");
    return tmp.string();
}

TEST(AndroidBridgeTest, VersionStringReturned) {
    std::string ver = AndroidNodeBridge::version_string();
    EXPECT_FALSE(ver.empty());
    EXPECT_NE(ver.find("RelayX C++20 Core"), std::string::npos);
}

TEST(AndroidBridgeTest, GenerateIdentityJson) {
    std::string json = AndroidNodeBridge::generate_identity_json();
    EXPECT_FALSE(json.empty());
    EXPECT_NE(json.find("\"device_id\":"), std::string::npos);
    EXPECT_NE(json.find("\"public_key_hex\":"), std::string::npos);
    EXPECT_NE(json.find("\"private_key_hex\":"), std::string::npos);
}

TEST(AndroidBridgeTest, NodeCreateAndProperties) {
    std::string db_path = make_db_path("create");
    auto res = AndroidNodeBridge::create(db_path, "", "", false);
    ASSERT_TRUE(res.is_ok());

    auto node = std::move(res.value());
    EXPECT_FALSE(node->device_id_string().empty());
    EXPECT_FALSE(node->public_key_hex().empty());
    EXPECT_FALSE(node->is_gateway());
    EXPECT_EQ(node->stored_packet_count(), 0u);
}

TEST(AndroidBridgeTest, NodeCreateEmptyPathFails) {
    auto res = AndroidNodeBridge::create("", "", "", false);
    EXPECT_TRUE(res.is_err());
}

TEST(AndroidBridgeTest, NodeCreateWithHexKeys) {
    auto gen = DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());
    std::string pub_hex = gen.value().public_key().to_hex();
    const auto& priv_bytes = gen.value().private_key().value().bytes();
    std::ostringstream oss;
    for (uint8_t b : priv_bytes) {
        oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
    }
    std::string priv_hex = oss.str();

    std::string db_path = make_db_path("hex_keys");
    auto res = AndroidNodeBridge::create(db_path, pub_hex, priv_hex, false);
    ASSERT_TRUE(res.is_ok());
    auto node = std::move(res.value());

    EXPECT_EQ(node->public_key_hex(), pub_hex);
    EXPECT_EQ(node->device_id_string(), gen.value().device_id().to_string());
}

TEST(AndroidBridgeTest, RejectsLegacyStubIdentity) {
    auto res = AndroidNodeBridge::create(make_db_path("legacy_stub"), std::string(64, '1'),
                                         std::string(128, '2'), false);
    EXPECT_TRUE(res.is_err());
}

TEST(AndroidBridgeTest, NodeCreateWithInvalidHexKeysFails) {
    std::string db_path = make_db_path("invalid_hex");

    // Odd length hex
    auto res1 = AndroidNodeBridge::create(db_path, "123", "456", false);
    EXPECT_TRUE(res1.is_err());
    EXPECT_EQ(res1.error(), StoreErrorCode::InvalidInput);

    // Mismatched lengths (pub key 10 hex chars instead of 64)
    auto res2 = AndroidNodeBridge::create(db_path, "0011223344", std::string(128, 'a'), false);
    EXPECT_TRUE(res2.is_err());
    EXPECT_EQ(res2.error(), StoreErrorCode::InvalidInput);

    // Partial key provided (pub key only)
    auto res3 = AndroidNodeBridge::create(db_path, std::string(64, 'a'), "", false);
    EXPECT_TRUE(res3.is_err());
    EXPECT_EQ(res3.error(), StoreErrorCode::InvalidInput);
}

TEST(AndroidBridgeTest, CreateAndSignPacketStoresInDb) {
    std::string db_path = make_db_path("pkt");
    auto res = AndroidNodeBridge::create(db_path, "", "", false);
    ASSERT_TRUE(res.is_ok());

    auto node = std::move(res.value());
    std::vector<uint8_t> payload = {'S', 'O', 'S', ' ', 'A', 'l', 'e', 'r', 't'};

    auto pkt_res = node->create_and_sign_packet(
        PacketType::MESSAGE, Priority::CRITICAL, 3, payload
    );
    ASSERT_TRUE(pkt_res.is_ok());
    EXPECT_FALSE(pkt_res.value().empty());
    EXPECT_EQ(node->stored_packet_count(), 1u);

    std::string meta_json = node->get_packet_metadata_json();
    EXPECT_NE(meta_json.find("\"message_id\":\"" + pkt_res.value() + "\""), std::string::npos);
    EXPECT_NE(meta_json.find("\"packet_type\":\"MESSAGE\""), std::string::npos);
    EXPECT_NE(meta_json.find("\"priority\":\"CRITICAL\""), std::string::npos);

    // Guardrail check: ciphertext payload & key material are NOT exposed in JSON
    EXPECT_EQ(meta_json.find("SOS Alert"), std::string::npos);
    EXPECT_EQ(meta_json.find("private_key"), std::string::npos);
}

TEST(AndroidBridgeTest, SyncGatewayEmptyUrlFails) {
    std::string db_path = make_db_path("sync_err");
    auto res = AndroidNodeBridge::create(db_path, "", "", false);
    ASSERT_TRUE(res.is_ok());

    auto node = std::move(res.value());
    auto sync_res = node->sync_gateway("");
    EXPECT_TRUE(sync_res.is_err());
}

} // namespace
} // namespace android
} // namespace relayx
