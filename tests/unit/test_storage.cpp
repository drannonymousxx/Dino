// test_storage.cpp — Unit tests for Phase 3 SQLite persistence layer
// STORE-001..015

#include <gtest/gtest.h>

#include "relayx/storage/SqliteStore.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/common/MessageId.hpp"
#include "relayx/packet/Message.hpp"

#include <filesystem>
#include <vector>
#include <string>

namespace relayx {
namespace {

const std::string TEST_DB_PATH = "test_storage_temp.db";

void remove_test_db() {
    std::error_code ec;
    std::filesystem::remove(TEST_DB_PATH, ec);
    std::filesystem::remove(TEST_DB_PATH + "-wal", ec);
    std::filesystem::remove(TEST_DB_PATH + "-shm", ec);
}

class StorageTest : public ::testing::Test {
protected:
    void SetUp() override {
        remove_test_db();
    }

    void TearDown() override {
        remove_test_db();
    }

    Packet create_sample_packet(uint64_t created_at = 1000, uint64_t expires_at = 2000) {
        auto msg_res = Message::create(
            DeviceId("DEV_ORIGIN_NODE_01"),
            MessageType::SOS,
            Priority::HIGH,
            created_at,
            expires_at,
            "Hello Emergency Payload"
        );
        auto pkt_res = Packet::from_message(msg_res.value(), DEFAULT_TTL, 1);
        return pkt_res.value();
    }
};

TEST_F(StorageTest, OpenDatabaseSuccess) {
    auto res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(res.is_ok());
}

TEST_F(StorageTest, OpenDatabaseEmptyPathFails) {
    auto res = SqliteStore::open("");
    ASSERT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), StoreErrorCode::InvalidInput);
}

TEST_F(StorageTest, InsertAndRetrievePacket) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    std::string msg_id = MessageId::generate().value();
    Packet pkt = create_sample_packet();
    auto blob_res = Serializer::serialize(pkt);
    ASSERT_TRUE(blob_res.is_ok());
    auto blob = blob_res.value();

    auto insert_res = store.insert(msg_id, pkt, blob, 1050);
    ASSERT_TRUE(insert_res.is_ok());

    EXPECT_TRUE(store.exists(msg_id));

    auto get_res = store.get(msg_id);
    ASSERT_TRUE(get_res.is_ok());
    const auto& record = get_res.value();

    EXPECT_EQ(record.message_id, msg_id);
    EXPECT_EQ(record.packet_type, PacketType::MESSAGE);
    EXPECT_EQ(record.priority, Priority::HIGH);
    EXPECT_EQ(record.origin_device, pkt.origin_device_id().value());
    EXPECT_EQ(record.protocol_ver, 1);
    EXPECT_EQ(record.created_at, 1000u);
    EXPECT_EQ(record.expires_at, 2000u);
    EXPECT_EQ(record.state, DeliveryState::RECEIVED);
    EXPECT_EQ(record.blob, blob);
    EXPECT_EQ(record.received_at, 1050u);

    // Verify round-trip deserialization of stored blob
    auto deser_res = Serializer::deserialize(record.blob.data(), record.blob.size());
    ASSERT_TRUE(deser_res.is_ok());
    EXPECT_EQ(deser_res.value().packet_type(), pkt.packet_type());
}

TEST_F(StorageTest, DuplicateInsertRejected) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    std::string msg_id = MessageId::generate().value();
    Packet pkt = create_sample_packet();
    auto blob = Serializer::serialize(pkt).value();

    ASSERT_TRUE(store.insert(msg_id, pkt, blob, 1000).is_ok());

    auto dup_res = store.insert(msg_id, pkt, blob, 1000);
    ASSERT_TRUE(dup_res.is_err());
    EXPECT_EQ(dup_res.error(), StoreErrorCode::DuplicateEntry);
}

TEST_F(StorageTest, NotFoundReturnsError) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    const auto& store = store_res.value();

    EXPECT_FALSE(store.exists("nonexistent-id"));

    auto get_res = store.get("nonexistent-id");
    ASSERT_TRUE(get_res.is_err());
    EXPECT_EQ(get_res.error(), StoreErrorCode::NotFound);
}

TEST_F(StorageTest, StateTransitionsAndQuery) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    std::string msg_id = MessageId::generate().value();
    Packet pkt = create_sample_packet();
    auto blob = Serializer::serialize(pkt).value();

    ASSERT_TRUE(store.insert(msg_id, pkt, blob, 1000).is_ok());

    // Transition RECEIVED -> PENDING_FORWARD
    ASSERT_TRUE(store.set_state(msg_id, DeliveryState::PENDING_FORWARD).is_ok());
    EXPECT_EQ(store.get(msg_id).value().state, DeliveryState::PENDING_FORWARD);

    // Transition PENDING_FORWARD -> DELIVERED
    ASSERT_TRUE(store.set_state(msg_id, DeliveryState::DELIVERED).is_ok());
    EXPECT_EQ(store.get(msg_id).value().state, DeliveryState::DELIVERED);

    // DELIVERED state is terminal
    auto term_res = store.set_state(msg_id, DeliveryState::PENDING_FORWARD);
    ASSERT_TRUE(term_res.is_err());
    EXPECT_EQ(term_res.error(), StoreErrorCode::InvalidInput);

    // Transition RECEIVED -> DELIVERED directly without PENDING_FORWARD is rejected
    std::string msg_id2 = MessageId::generate().value();
    Packet pkt2 = create_sample_packet();
    auto blob2 = Serializer::serialize(pkt2).value();
    ASSERT_TRUE(store.insert(msg_id2, pkt2, blob2, 1000).is_ok());

    auto invalid_res = store.set_state(msg_id2, DeliveryState::DELIVERED);
    ASSERT_TRUE(invalid_res.is_err());
    EXPECT_EQ(invalid_res.error(), StoreErrorCode::InvalidInput);
}

TEST_F(StorageTest, GetByState) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    std::string id1 = MessageId::generate().value();
    std::string id2 = MessageId::generate().value();

    Packet pkt1 = create_sample_packet();
    Packet pkt2 = create_sample_packet();

    ASSERT_TRUE(store.insert(id1, pkt1, Serializer::serialize(pkt1).value(), 1000).is_ok());
    ASSERT_TRUE(store.insert(id2, pkt2, Serializer::serialize(pkt2).value(), 1000).is_ok());

    ASSERT_TRUE(store.set_state(id1, DeliveryState::PENDING_FORWARD).is_ok());

    auto pending = store.get_by_state(DeliveryState::PENDING_FORWARD).value();
    ASSERT_EQ(pending.size(), 1u);
    EXPECT_EQ(pending[0].message_id, id1);

    auto received = store.get_by_state(DeliveryState::RECEIVED).value();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].message_id, id2);
}

TEST_F(StorageTest, PurgeExpiredPackets) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    std::string exp_id = MessageId::generate().value();
    std::string valid_id = MessageId::generate().value();

    // Expired at epoch 500
    Packet exp_pkt = create_sample_packet(100, 500);
    // Expires at epoch 2000
    Packet valid_pkt = create_sample_packet(100, 2000);

    ASSERT_TRUE(store.insert(exp_id, exp_pkt, Serializer::serialize(exp_pkt).value(), 100).is_ok());
    ASSERT_TRUE(store.insert(valid_id, valid_pkt, Serializer::serialize(valid_pkt).value(), 100).is_ok());

    EXPECT_EQ(store.count().value(), 2);

    // Purge at epoch 1000
    auto purge_res = store.purge_expired(1000);
    ASSERT_TRUE(purge_res.is_ok());
    EXPECT_EQ(purge_res.value(), 1);

    EXPECT_FALSE(store.exists(exp_id));
    EXPECT_TRUE(store.exists(valid_id));
    EXPECT_EQ(store.count().value(), 1);
}

TEST_F(StorageTest, ReplayHashPersistenceAndRestart) {
    std::string hash1 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    std::string hash2 = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

    {
        auto store_res = SqliteStore::open(TEST_DB_PATH);
        ASSERT_TRUE(store_res.is_ok());
        auto& store = store_res.value();

        ASSERT_TRUE(store.mark_seen(hash1, 2000).is_ok());
        ASSERT_TRUE(store.mark_seen(hash2, 500).is_ok());

        EXPECT_TRUE(store.is_seen(hash1, 1000));
        EXPECT_FALSE(store.is_seen(hash2, 1000)); // expired
    }

    // Reopen database to verify persistence across restart
    {
        auto store_res = SqliteStore::open(TEST_DB_PATH);
        ASSERT_TRUE(store_res.is_ok());
        const auto& store = store_res.value();

        EXPECT_TRUE(store.is_seen(hash1, 1000));
        EXPECT_FALSE(store.is_seen(hash2, 1000));

        MemoryReplayFilter mem_filter;
        ASSERT_TRUE(store.load_into(mem_filter, 1000).is_ok());

        // Memory filter should have loaded non-expired hash1
        EXPECT_TRUE(mem_filter.is_duplicate_or_invalid(hash1, 1000, 2000, 1000));
    }
}


TEST_F(StorageTest, OversizedBlobRejected) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    std::string msg_id = MessageId::generate().value();
    Packet pkt = create_sample_packet();
    std::vector<uint8_t> oversized_blob(MAX_PACKET_SIZE + 1, 0xFF);

    auto res = store.insert(msg_id, pkt, oversized_blob, 1000);
    ASSERT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), StoreErrorCode::BlobTooLarge);
}

TEST_F(StorageTest, STRESS001_SqliteStoreBulkOperationsAndPurge) {
    auto store_res = SqliteStore::open(TEST_DB_PATH);
    ASSERT_TRUE(store_res.is_ok());
    auto& store = store_res.value();

    Packet pkt = create_sample_packet();
    std::vector<uint8_t> blob = {0x01, 0x02, 0x03, 0x04};

    for (int i = 0; i < 50; ++i) {
        std::string msg_id = MessageId::generate().value();
        auto res = store.insert(msg_id, pkt, blob, 1000 + i);
        ASSERT_TRUE(res.is_ok());
    }

    auto count_res = store.count();
    ASSERT_TRUE(count_res.is_ok());
    EXPECT_EQ(count_res.value(), 50);

    auto purge_res = store.purge_expired(10000);
    ASSERT_TRUE(purge_res.is_ok());
}

} // namespace
} // namespace relayx
