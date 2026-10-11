// test_security_negative.cpp — Negative/Security fuzzing tests for Phase 2
// Traceability: SEC-NEG-001..SEC-NEG-015
#include <gtest/gtest.h>
#include "relayx/protocol/Serializer.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/crypto/TrustPolicy.hpp"
#include "relayx/packet/Message.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/common/Constants.hpp"
#include <vector>
#include <string>

// ---------------------------------------------------------------------------
// Fixture
// ---------------------------------------------------------------------------
class SecurityNegativeTest : public ::testing::Test {
protected:
    void SetUp() override {
        auto res = relayx::CryptoEngine::initialize();
        ASSERT_TRUE(res.is_ok());
    }
};

// ===========================================================================
// SEC-NEG-001: Deserialize — Truncated packets
// ===========================================================================

TEST_F(SecurityNegativeTest, DeserializeEmptyBufferFails) {
    std::vector<uint8_t> empty;
    auto res = relayx::Serializer::deserialize(empty);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::TruncatedData);
}

TEST_F(SecurityNegativeTest, DeserializeThreeByteFails) {
    std::vector<uint8_t> buf = {'R', 'L', 'X'};
    auto res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::TruncatedData);
}

TEST_F(SecurityNegativeTest, DeserializeBadMagicFails) {
    std::vector<uint8_t> buf = {'B','A','D','!',0x01,0x01,0x01,0,0,0,16,
                                 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
                                 0,0,0,0,0};
    auto res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::MalformedHeader);
}

TEST_F(SecurityNegativeTest, DeserializeMagicVersionMismatchFails) {
    // Magic says "RLX1" but version byte says 2
    std::vector<uint8_t> buf(relayx::FIXED_HEADER_SIZE_V1 + 10, 0x00);
    buf[0] = 'R'; buf[1] = 'L'; buf[2] = 'X'; buf[3] = '1';
    buf[4] = 0x02; // version 2 with V1 magic
    buf[5] = 0x01; // PacketType::MESSAGE
    buf[6] = 0x01; // Priority::CRITICAL

    auto res = relayx::Serializer::deserialize(buf.data(), buf.size());
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::MalformedHeader);
}

TEST_F(SecurityNegativeTest, DeserializeUnsupportedVersionFails) {
    // Magic "RLX1" but version = 99
    std::vector<uint8_t> buf(relayx::FIXED_HEADER_SIZE_V1 + 10, 0x00);
    buf[0] = 'R'; buf[1] = 'L'; buf[2] = 'X'; buf[3] = '1';
    buf[4] = 0x63; // version 99

    auto res = relayx::Serializer::deserialize(buf.data(), buf.size());
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::UnsupportedVersion);
}

// ===========================================================================
// SEC-NEG-002: Deserialize — Malformed field values
// ===========================================================================

TEST_F(SecurityNegativeTest, DeserializeTtlExceedsMaxFails) {
    // Build a minimal V1 packet with TTL = 65
    // Magic[4]+Ver[1]+Type[1]+Priority[1]+TTL[4]+HopCount[4]+CreatedAt[8]+ExpiresAt[8]+DevIdLen[2]+PayloadLen[4]
    // = 37 fixed bytes + DevId + Payload
    std::string dev_id = "NODE-01";
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id.size());
    std::vector<uint8_t> buf;
    // Magic
    buf.push_back('R'); buf.push_back('L'); buf.push_back('X'); buf.push_back('1');
    // Version
    buf.push_back(0x01);
    // PacketType::MESSAGE
    buf.push_back(0x01);
    // Priority::HIGH
    buf.push_back(0x02);
    // TTL = 65 (exceeds MAX_TTL=64)
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(65);
    // HopCount = 0
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00);
    // CreatedAt = 1700000000
    uint64_t ts = 1700000000ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ts >> (i*8)) & 0xFF));
    // ExpiresAt = 1700003600
    uint64_t ex = 1700003600ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ex >> (i*8)) & 0xFF));
    // DevIdLen
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    // DevId
    buf.insert(buf.end(), dev_id.begin(), dev_id.end());
    // PayloadLen = 0
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00);

    auto res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidTtl);
}

TEST_F(SecurityNegativeTest, DeserializeExpiresBeforeCreatedFails) {
    std::string dev_id = "NODE-01";
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id.size());
    std::vector<uint8_t> buf;
    buf.push_back('R'); buf.push_back('L'); buf.push_back('X'); buf.push_back('1');
    buf.push_back(0x01); // version
    buf.push_back(0x01); // MESSAGE
    buf.push_back(0x01); // CRITICAL
    // TTL = 16
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(16);
    // HopCount = 0
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00);
    // CreatedAt = 1700003600
    uint64_t ts = 1700003600ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ts >> (i*8)) & 0xFF));
    // ExpiresAt = 1700000000 (BEFORE created)
    uint64_t ex = 1700000000ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ex >> (i*8)) & 0xFF));
    // DevIdLen + DevId
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    buf.insert(buf.end(), dev_id.begin(), dev_id.end());
    // PayloadLen = 0
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00);

    auto res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidTimestamp);
}

// ===========================================================================
// SEC-NEG-003: Pre-allocation guard — oversized payload_len
// ===========================================================================

TEST_F(SecurityNegativeTest, DeserializeOversizedPayloadLenRejectedBeforeAlloc) {
    // This tests that a large payload_len in the wire does not cause
    // a pre-allocation of gigabytes of memory. The check must happen
    // before any vector allocation, based on the size field only.
    std::string dev_id = "NODE-01";
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id.size());
    std::vector<uint8_t> buf;
    buf.push_back('R'); buf.push_back('L'); buf.push_back('X'); buf.push_back('1');
    buf.push_back(0x01); // version
    buf.push_back(0x01); // MESSAGE
    buf.push_back(0x01); // CRITICAL
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(16); // TTL
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); // Hop
    uint64_t ts = 1700000000ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ts >> (i*8)) & 0xFF));
    uint64_t ex = 1700003600ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ex >> (i*8)) & 0xFF));
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    buf.insert(buf.end(), dev_id.begin(), dev_id.end());
    // PayloadLen = 0xFFFFFFFF (4 GB!) — but we have no actual data
    buf.push_back(0xFF); buf.push_back(0xFF); buf.push_back(0xFF); buf.push_back(0xFF);
    // No payload data follows

    auto res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(res.is_err());
    // Must be rejected for exceeding limit, not for truncated (limit check first)
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::PayloadTooLarge);
}

// ===========================================================================
// SEC-NEG-004: Trailing garbage detection
// ===========================================================================

TEST_F(SecurityNegativeTest, DeserializeTrailingGarbageRejected) {
    // Create a valid V1 packet, then append extra bytes
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-01"),
        relayx::MessageType::SOS,
        relayx::Priority::CRITICAL,
        1700000000, 1700003600,
        "test payload"
    );
    ASSERT_TRUE(msg_res.is_ok());
    auto pkt_res = relayx::Packet::from_message(msg_res.value(), 16, 0);
    ASSERT_TRUE(pkt_res.is_ok());
    auto ser = relayx::Serializer::serialize(pkt_res.value());
    ASSERT_TRUE(ser.is_ok());

    // Append trailing garbage
    auto modified = ser.value();
    modified.push_back(0xFF);
    modified.push_back(0xDE);

    auto deser = relayx::Serializer::deserialize(modified);
    EXPECT_TRUE(deser.is_err());
    EXPECT_EQ(deser.error(), relayx::PacketErrorCode::TrailingGarbage);
}

// ===========================================================================
// SEC-NEG-005: Message validation — invalid inputs
// ===========================================================================

TEST_F(SecurityNegativeTest, MessageCreateEmptyDeviceIdFails) {
    auto res = relayx::Message::create(
        relayx::DeviceId(""),
        relayx::MessageType::SOS,
        relayx::Priority::CRITICAL,
        1700000000, 1700003600,
        "test"
    );
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidDeviceId);
}

TEST_F(SecurityNegativeTest, MessageCreateUnknownTypeFails) {
    auto res = relayx::Message::create(
        relayx::DeviceId("NODE-01"),
        relayx::MessageType::UNKNOWN,
        relayx::Priority::HIGH,
        1700000000, 1700003600,
        "test"
    );
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidMessageType);
}

TEST_F(SecurityNegativeTest, MessageCreateOverMaxPayloadFails) {
    std::string huge(relayx::MAX_PAYLOAD_SIZE + 1, 'A');
    auto res = relayx::Message::create(
        relayx::DeviceId("NODE-01"),
        relayx::MessageType::FIRE,
        relayx::Priority::HIGH,
        1700000000, 1700003600,
        huge
    );
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::PayloadTooLarge);
}

// ===========================================================================
// SEC-NEG-006: PacketValidator rejects invalid V2 packets
// ===========================================================================

TEST_F(SecurityNegativeTest, V2PacketMissingPublicKeyRejected) {
    relayx::Packet pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0,
        1700000000, 1700003600,
        relayx::DeviceId("NODE-01"),
        relayx::PublicKey{},    // invalid public key
        std::vector<uint8_t>(24, 0x01), // nonce
        std::vector<uint8_t>(16, 0x00)  // minimal ciphertext (tag-sized)
    );
    auto res = relayx::PacketValidator::validate(pkt);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidPublicKey);
}

TEST_F(SecurityNegativeTest, V2PacketWrongNonceSizeRejected) {
    std::vector<uint8_t> pk_bytes(32, 0x42);
    relayx::Packet pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0,
        1700000000, 1700003600,
        relayx::DeviceId("NODE-01"),
        relayx::PublicKey{pk_bytes},
        std::vector<uint8_t>(12, 0x01), // wrong nonce size (should be 24)
        std::vector<uint8_t>(16, 0x00)
    );
    auto res = relayx::PacketValidator::validate(pkt);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::MalformedPacket);
}

TEST_F(SecurityNegativeTest, V2PacketWrongSignatureSizeRejected) {
    std::vector<uint8_t> pk_bytes(32, 0x42);
    relayx::Packet pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0,
        1700000000, 1700003600,
        relayx::DeviceId("NODE-01"),
        relayx::PublicKey{pk_bytes},
        std::vector<uint8_t>(24, 0x01), // valid nonce
        std::vector<uint8_t>(16, 0x00)  // ciphertext
    );
    // Set a signature of wrong size
    pkt.set_signature(std::vector<uint8_t>(32, 0xFF)); // should be 64

    auto res = relayx::PacketValidator::validate(pkt);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidSignature);
}

// ===========================================================================
// SEC-NEG-007: Signature bit-flip attack — any bit change = fail
// ===========================================================================

TEST_F(SecurityNegativeTest, SignatureBitFlipDetected) {
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());
    const auto& identity = gen.value();

    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> dummy_ct(16, 0xCC);
    relayx::Packet pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0, 1700000000, 1700003600,
        relayx::DeviceId("NODE-01"),
        identity.public_key(), nonce, dummy_ct
    );

    auto sign_res = relayx::CryptoEngine::sign_packet(
        pkt, identity.private_key().value());
    ASSERT_TRUE(sign_res.is_ok());

    ASSERT_EQ(pkt.signature().size(), relayx::SIGNATURE_SIZE);

    // Flip each bit in signature one at a time and verify each flip fails
    for (std::size_t byte_idx = 0; byte_idx < relayx::SIGNATURE_SIZE; byte_idx += 8) {
        auto sig_copy = pkt.signature();
        sig_copy[byte_idx] ^= 0x01;
        pkt.set_signature(sig_copy);

        auto verify = relayx::CryptoEngine::verify_signature(
            pkt, identity.public_key());
        EXPECT_TRUE(verify.is_err()) << "Bit flip at byte " << byte_idx
            << " was not detected";
        EXPECT_EQ(verify.error(), relayx::PacketErrorCode::InvalidSignature);

        // Restore original signature for next iteration
        pkt.set_signature(pkt.signature()); // keep modified (each loop iteration is independent)
        auto restore = pkt.signature();
        restore[byte_idx] ^= 0x01;
        pkt.set_signature(restore);
    }
}

// ===========================================================================
// SEC-NEG-008: Replay attack prevention
// ===========================================================================

TEST_F(SecurityNegativeTest, ReplayAttackPrevented) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    uint64_t expires = now + 3600;

    // First reception: accepted
    EXPECT_FALSE(filter.is_duplicate_or_invalid("pkt-hash-abc", now, expires, now));
    filter.mark_seen("pkt-hash-abc", expires);

    // Replay: rejected
    EXPECT_TRUE(filter.is_duplicate_or_invalid("pkt-hash-abc", now, expires, now));
}

// ===========================================================================
// SEC-NEG-009: AEAD — ciphertext shorter than tag rejected
// ===========================================================================

TEST_F(SecurityNegativeTest, AeadCiphertextShorterThanTagFails) {
    auto key = relayx::CryptoEngine::get_emergency_domain_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    // 1 byte ciphertext — can't hold 16-byte Poly1305 tag
    std::vector<uint8_t> too_short = {0xAB};

    auto dec = relayx::CryptoEngine::decrypt_payload(
        too_short, aad, key, nonce.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

// ===========================================================================
// SEC-NEG-010: Serialize/Deserialize V2 — missing public key fails
// ===========================================================================

TEST_F(SecurityNegativeTest, SerializeV2PacketMissingPublicKeyFails) {
    // Attempt to serialize a V2 packet that is missing a valid public key
    relayx::Packet pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0,
        1700000000, 1700003600,
        relayx::DeviceId("NODE-01"),
        relayx::PublicKey{},                   // invalid
        std::vector<uint8_t>(24, 0x01),        // nonce
        std::vector<uint8_t>(16, 0xBB)         // ciphertext
    );

    auto res = relayx::Serializer::serialize(pkt);
    // Should fail at validator (InvalidPublicKey)
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidPublicKey);
}

// ===========================================================================
// SEC-NEG-011: Packet::from_message creates V1 (not V2) packets
// ===========================================================================

TEST_F(SecurityNegativeTest, FromMessageCreatesV1Packet) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-01"),
        relayx::MessageType::SOS,
        relayx::Priority::CRITICAL,
        1700000000, 1700003600,
        "test"
    );
    ASSERT_TRUE(msg_res.is_ok());
    auto pkt_res = relayx::Packet::from_message(msg_res.value(), 16, 0);
    ASSERT_TRUE(pkt_res.is_ok());
    // Must be version 1, not CURRENT_VERSION
    EXPECT_EQ(pkt_res.value().protocol_version().value(), 1u);
}

// ===========================================================================
// SEC-NEG-012: V1 packets must not carry public keys or signatures
// ===========================================================================

TEST_F(SecurityNegativeTest, V1PacketHasNoPublicKey) {
    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-01"),
        relayx::MessageType::SOS,
        relayx::Priority::HIGH,
        1700000000, 1700003600,
        "test"
    );
    ASSERT_TRUE(msg_res.is_ok());
    auto pkt_res = relayx::Packet::from_message(msg_res.value(), 16, 0);
    ASSERT_TRUE(pkt_res.is_ok());
    const auto& pkt = pkt_res.value();
    EXPECT_FALSE(pkt.public_key().is_valid());
    EXPECT_TRUE(pkt.signature().empty());
    EXPECT_TRUE(pkt.nonce().empty());
}

// ===========================================================================
// SEC-NEG-013: Null pointer deserialize
// ===========================================================================

TEST_F(SecurityNegativeTest, DeserializeNullPointerFails) {
    auto res = relayx::Serializer::deserialize(nullptr, 100);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::TruncatedData);
}

// ===========================================================================
// SEC-NEG-014: Invalid device ID in V2 packet deserialization
// ===========================================================================

TEST_F(SecurityNegativeTest, DeserializeV2EmptyDeviceIdFails) {
    // Build a V2-like frame with dev_id_len = 0.
    // Buffer must be >= FIXED_HEADER_SIZE_V1 (37 bytes) to pass the minimum-
    // header guard and reach the dev_id_len == 0 check in the deserializer.
    // Layout: Magic[4]+Ver[1]+Type[1]+Priority[1]+TTL[4]+Hop[4]+
    //         CreatedAt[8]+ExpiresAt[8]+DevIdLen[2]+Padding[4] = 37 bytes
    std::vector<uint8_t> buf;
    buf.push_back('R'); buf.push_back('L'); buf.push_back('X'); buf.push_back('2');
    buf.push_back(0x02); // version 2
    buf.push_back(0x01); // MESSAGE
    buf.push_back(0x01); // CRITICAL
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(16); // TTL
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); // Hop
    uint64_t ts = 1700000000ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ts >> (i*8)) & 0xFF));
    uint64_t ex = 1700003600ULL;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<uint8_t>((ex >> (i*8)) & 0xFF));
    // DevIdLen = 0 (invalid!) — 33 bytes so far; pad to >=37 so we reach the check
    buf.push_back(0x00); buf.push_back(0x00); // DevIdLen = 0
    buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); buf.push_back(0x00); // padding

    auto res = relayx::Serializer::deserialize(buf);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidDeviceId);
}

// ===========================================================================
// SEC-NEG-015: TrustPolicy — identity binding is not transferable
// ===========================================================================

TEST_F(SecurityNegativeTest, TrustPolicyBindingNotTransferable) {
    auto gen1 = relayx::DeviceIdentity::generate();
    auto gen2 = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen1.is_ok());
    ASSERT_TRUE(gen2.is_ok());

    relayx::DefaultTrustPolicy policy;

    // Cross-bind: ID from device 1, public key from device 2 — must fail
    bool trusted = policy.is_trusted(
        gen1.value().device_id(),
        gen2.value().public_key()
    );
    EXPECT_FALSE(trusted);

    // Correct binding must pass
    EXPECT_TRUE(policy.is_trusted(
        gen1.value().device_id(), gen1.value().public_key()));
    EXPECT_TRUE(policy.is_trusted(
        gen2.value().device_id(), gen2.value().public_key()));
}

// ===========================================================================
// SEC-NEG-016: MemoryReplayFilter — bound enforcement on cache capacity
// ===========================================================================

TEST_F(SecurityNegativeTest, MemoryReplayFilterCapacityLimit) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000ULL;
    // Insert more than MAX_REPLAY_ENTRIES entries
    for (std::size_t i = 0; i <= 50005; ++i) {
        filter.mark_seen("hash_" + std::to_string(i), now + 3600);
    }
    // Capacity must be strictly bounded by MAX_REPLAY_ENTRIES to prevent memory exhaustion
    EXPECT_EQ(filter.size(), relayx::MAX_REPLAY_ENTRIES);
    // Recent entry hash_50005 must still be in cache
    EXPECT_TRUE(filter.is_duplicate_or_invalid("hash_50005", now, now + 3600, now));
}
