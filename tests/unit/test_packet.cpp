#include <gtest/gtest.h>
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/common/Constants.hpp"

TEST(PacketTest, CreateFromMessage) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("DEV-NODE-01"),
        relayx::MessageType::TRAPPED,
        relayx::Priority::CRITICAL,
        1700000000,
        1700007200,
        "Trapped under debris"
    );

    ASSERT_TRUE(msg_res.is_ok());

    auto pkt_res = relayx::Packet::from_message(msg_res.value(), 16, 0);
    ASSERT_TRUE(pkt_res.is_ok());

    const auto& pkt = pkt_res.value();
    EXPECT_EQ(pkt.protocol_version().value(), 1);
    EXPECT_EQ(pkt.packet_type(), relayx::PacketType::MESSAGE);
    EXPECT_EQ(pkt.priority(), relayx::Priority::CRITICAL);
    EXPECT_EQ(pkt.ttl(), 16);
    EXPECT_EQ(pkt.hop_count(), 0);
    EXPECT_EQ(pkt.origin_device_id().to_string(), "DEV-NODE-01");
}

TEST(PacketTest, ValidateTtlLimits) {
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::MESSAGE,
        relayx::Priority::NORMAL,
        relayx::MAX_TTL + 1, // Exceeds limit 64
        0,
        1700000000,
        1700003600,
        relayx::DeviceId("NODE-01"),
        {0x01, 0x02}
    );

    auto val = relayx::PacketValidator::validate(pkt);
    EXPECT_TRUE(val.is_err());
    EXPECT_EQ(val.error(), relayx::PacketErrorCode::InvalidTtl);
}

TEST(PacketTest, AllowZeroTtl) {
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::MESSAGE,
        relayx::Priority::NORMAL,
        0, // Valid TTL 0 (local delivery only)
        5,
        1700000000,
        1700003600,
        relayx::DeviceId("NODE-01"),
        {0x01, 0x02}
    );

    auto val = relayx::PacketValidator::validate(pkt);
    EXPECT_TRUE(val.is_ok());
}
