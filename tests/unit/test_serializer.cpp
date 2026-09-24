#include <gtest/gtest.h>
#include "relayx/protocol/Serializer.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/common/Constants.hpp"

TEST(SerializerTest, RoundTripFidelity) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("ROUTER-NODE-99"),
        relayx::MessageType::RESOURCE,
        relayx::Priority::HIGH,
        1700000000,
        1700003600,
        "Water & First Aid Station at Gym"
    );

    ASSERT_TRUE(msg_res.is_ok());

    auto pkt_res = relayx::Packet::from_message(msg_res.value(), 16, 2);
    ASSERT_TRUE(pkt_res.is_ok());

    auto ser_res = relayx::Serializer::serialize(pkt_res.value());
    ASSERT_TRUE(ser_res.is_ok());

    auto deser_res = relayx::Serializer::deserialize(ser_res.value());
    ASSERT_TRUE(deser_res.is_ok());

    const auto& orig = pkt_res.value();
    const auto& deser = deser_res.value();

    EXPECT_EQ(deser.protocol_version().value(), orig.protocol_version().value());
    EXPECT_EQ(deser.packet_type(), orig.packet_type());
    EXPECT_EQ(deser.priority(), orig.priority());
    EXPECT_EQ(deser.ttl(), orig.ttl());
    EXPECT_EQ(deser.hop_count(), orig.hop_count());
    EXPECT_EQ(deser.created_at(), orig.created_at());
    EXPECT_EQ(deser.expires_at(), orig.expires_at());
    EXPECT_EQ(deser.origin_device_id().to_string(), orig.origin_device_id().to_string());
    EXPECT_EQ(deser.payload(), orig.payload());
}

TEST(SerializerTest, GoldenByteCompatibility) {
    // Construct a known packet and verify exact canonical byte sequence layout
    std::vector<uint8_t> payload = {'T', 'E', 'S', 'T'};
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::MESSAGE,
        relayx::Priority::NORMAL,
        16, // TTL
        0,  // Hop
        0x0102030405060708ULL, // Created
        0x0102030405060709ULL, // Expires
        relayx::DeviceId("DEV1"),
        payload
    );

    auto ser_res = relayx::Serializer::serialize(pkt);
    ASSERT_TRUE(ser_res.is_ok());
    const auto& bytes = ser_res.value();

    // Verify fixed header magic and metadata bytes
    EXPECT_EQ(bytes[0], 'R');
    EXPECT_EQ(bytes[1], 'L');
    EXPECT_EQ(bytes[2], 'X');
    EXPECT_EQ(bytes[3], '1');
    EXPECT_EQ(bytes[4], 1); // Version 1
    EXPECT_EQ(bytes[5], static_cast<uint8_t>(relayx::PacketType::MESSAGE)); // PktType 1
    EXPECT_EQ(bytes[6], static_cast<uint8_t>(relayx::Priority::NORMAL));    // Priority 3

    // Verify device ID string offset and length
    uint16_t dev_id_len = (static_cast<uint16_t>(bytes[31]) << 8) | static_cast<uint16_t>(bytes[32]);
    EXPECT_EQ(dev_id_len, 4);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(&bytes[33]), 4), "DEV1");
}

TEST(SerializerTest, BoundaryZeroBytePayload) {
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::PEER_HELLO,
        relayx::Priority::LOW,
        16,
        0,
        1700000000,
        1700003600,
        relayx::DeviceId("DEV-ZERO"),
        {}
    );

    auto ser_res = relayx::Serializer::serialize(pkt);
    ASSERT_TRUE(ser_res.is_ok());

    auto deser_res = relayx::Serializer::deserialize(ser_res.value());
    ASSERT_TRUE(deser_res.is_ok());
    EXPECT_EQ(deser_res.value().payload().size(), 0);
}

TEST(SerializerTest, BoundaryMaxPayloadSize) {
    std::vector<uint8_t> max_payload(relayx::MAX_PAYLOAD_SIZE, 'A');
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::MESSAGE,
        relayx::Priority::CRITICAL,
        16,
        0,
        1700000000,
        1700003600,
        relayx::DeviceId("NODE-MAX"),
        max_payload
    );

    auto ser_res = relayx::Serializer::serialize(pkt);
    ASSERT_TRUE(ser_res.is_ok());

    auto deser_res = relayx::Serializer::deserialize(ser_res.value());
    ASSERT_TRUE(deser_res.is_ok());
    EXPECT_EQ(deser_res.value().payload().size(), relayx::MAX_PAYLOAD_SIZE);
}

TEST(SerializerTest, BoundaryExceedMaxPayloadSize) {
    std::vector<uint8_t> oversized_payload(relayx::MAX_PAYLOAD_SIZE + 1, 'B');
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::MESSAGE,
        relayx::Priority::CRITICAL,
        16,
        0,
        1700000000,
        1700003600,
        relayx::DeviceId("NODE-OVER"),
        oversized_payload
    );

    auto ser_res = relayx::Serializer::serialize(pkt);
    EXPECT_TRUE(ser_res.is_err());
    EXPECT_EQ(ser_res.error(), relayx::PacketErrorCode::PayloadTooLarge);
}

TEST(SerializerTest, RejectTruncatedHeader) {
    std::vector<uint8_t> truncated_buf = {'R', 'L', 'X', '1', 1, 1}; // Only 6 bytes
    auto deser_res = relayx::Serializer::deserialize(truncated_buf);
    EXPECT_TRUE(deser_res.is_err());
    EXPECT_EQ(deser_res.error(), relayx::PacketErrorCode::TruncatedData);
}

TEST(SerializerTest, RejectInvalidMagicHeader) {
    std::vector<uint8_t> bad_magic(relayx::FIXED_HEADER_SIZE + 10, 'Z');
    auto deser_res = relayx::Serializer::deserialize(bad_magic);
    EXPECT_TRUE(deser_res.is_err());
    EXPECT_EQ(deser_res.error(), relayx::PacketErrorCode::MalformedHeader);
}

TEST(SerializerTest, RejectTrailingGarbage) {
    relayx::Packet pkt(
        relayx::ProtocolVersion(1),
        relayx::PacketType::PEER_HELLO,
        relayx::Priority::LOW,
        16,
        0,
        1700000000,
        1700003600,
        relayx::DeviceId("DEV-TEST"),
        {0x01}
    );

    auto ser_res = relayx::Serializer::serialize(pkt);
    ASSERT_TRUE(ser_res.is_ok());

    auto buf = ser_res.value();
    buf.push_back(0xFF); // Trailing garbage byte

    auto deser_res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(deser_res.is_err());
    EXPECT_EQ(deser_res.error(), relayx::PacketErrorCode::TrailingGarbage);
}
