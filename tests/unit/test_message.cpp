#include <gtest/gtest.h>
#include "relayx/packet/Message.hpp"
#include "relayx/common/MessageId.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/common/Constants.hpp"

TEST(MessageTest, UniqueUuidV4Generation) {
    auto id1 = relayx::MessageId::generate();
    auto id2 = relayx::MessageId::generate();

    EXPECT_TRUE(id1.is_valid());
    EXPECT_TRUE(id2.is_valid());
    EXPECT_NE(id1.to_string(), id2.to_string());
    EXPECT_EQ(id1.to_string().length(), 36);
}

TEST(MessageTest, ValidMessageConstruction) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-001"),
        relayx::MessageType::MEDICAL,
        relayx::Priority::HIGH,
        1700000000,
        1700003600,
        "Medical supplies needed"
    );

    ASSERT_TRUE(msg_res.is_ok());
    const auto& msg = msg_res.value();
    EXPECT_TRUE(msg.message_id().is_valid());
    EXPECT_EQ(msg.origin_device_id().to_string(), "NODE-001");
    EXPECT_EQ(msg.message_type(), relayx::MessageType::MEDICAL);
    EXPECT_EQ(msg.priority(), relayx::Priority::HIGH);
    EXPECT_EQ(msg.created_at(), 1700000000);
    EXPECT_EQ(msg.expires_at(), 1700003600);
}

TEST(MessageTest, RejectInvalidTimestamp) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-001"),
        relayx::MessageType::SOS,
        relayx::Priority::CRITICAL,
        1700003600,
        1700000000, // expires_at < created_at
        "Invalid timestamps"
    );

    EXPECT_TRUE(msg_res.is_err());
    EXPECT_EQ(msg_res.error(), relayx::PacketErrorCode::InvalidTimestamp);
}

TEST(MessageTest, RejectInvalidDeviceId) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId(""), // Empty device ID
        relayx::MessageType::FIRE,
        relayx::Priority::HIGH,
        1700000000,
        1700003600,
        "Fire reported"
    );

    EXPECT_TRUE(msg_res.is_err());
    EXPECT_EQ(msg_res.error(), relayx::PacketErrorCode::InvalidDeviceId);
}

TEST(MessageTest, RejectOversizedPayload) {
    std::string large_payload(relayx::MAX_PAYLOAD_SIZE + 1, 'X');
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-001"),
        relayx::MessageType::STATUS,
        relayx::Priority::LOW,
        1700000000,
        1700003600,
        large_payload
    );

    EXPECT_TRUE(msg_res.is_err());
    EXPECT_EQ(msg_res.error(), relayx::PacketErrorCode::PayloadTooLarge);
}
