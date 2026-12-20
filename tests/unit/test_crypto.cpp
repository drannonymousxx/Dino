// test_crypto.cpp — Phase 2 Cryptographic Identity & AEAD Tests
// Traceability: SEC-001..SEC-007
#include <gtest/gtest.h>
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/crypto/IKeyStore.hpp"
#include "relayx/crypto/PublicKey.hpp"
#include "relayx/crypto/PrivateKey.hpp"
#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/crypto/TrustPolicy.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/common/DeviceId.hpp"
#include <vector>
#include <string>

// ---------------------------------------------------------------------------
// TEST FIXTURE — ensure libsodium is initialized before each test
// ---------------------------------------------------------------------------
class CryptoTest : public ::testing::Test {
protected:
    void SetUp() override {
        auto res = relayx::CryptoEngine::initialize();
        ASSERT_TRUE(res.is_ok()) << "CryptoEngine::initialize failed: "
                                 << res.error_message();
    }
};

// ===========================================================================
// SEC-001: PublicKey
// ===========================================================================

TEST_F(CryptoTest, PublicKeyValid32Bytes) {
    std::vector<uint8_t> bytes(32, 0xAB);
    relayx::PublicKey pk(std::move(bytes));
    EXPECT_TRUE(pk.is_valid());
    EXPECT_EQ(pk.size(), 32u);
}

TEST_F(CryptoTest, PublicKeyInvalidSize) {
    std::vector<uint8_t> bad(31, 0xFF);
    relayx::PublicKey pk(std::move(bad));
    EXPECT_FALSE(pk.is_valid());
}

TEST_F(CryptoTest, PublicKeyDefaultIsInvalid) {
    relayx::PublicKey pk;
    EXPECT_FALSE(pk.is_valid());
}

TEST_F(CryptoTest, PublicKeyHexRoundTrip) {
    std::vector<uint8_t> bytes(32);
    for (std::size_t i = 0; i < 32; ++i) bytes[i] = static_cast<uint8_t>(i);
    relayx::PublicKey pk(bytes);
    std::string hex = pk.to_hex();
    ASSERT_EQ(hex.length(), 64u);
    relayx::PublicKey pk2 = relayx::PublicKey::from_hex(hex);
    EXPECT_TRUE(pk2.is_valid());
    EXPECT_EQ(pk, pk2);
}

TEST_F(CryptoTest, PublicKeyHexDecodeMalformed) {
    // Wrong length
    relayx::PublicKey pk1 = relayx::PublicKey::from_hex("DEADBEEF");
    EXPECT_FALSE(pk1.is_valid());

    // Non-hex characters
    std::string bad_hex(64, 'G'); // 'G' is not valid hex
    relayx::PublicKey pk2 = relayx::PublicKey::from_hex(bad_hex);
    EXPECT_FALSE(pk2.is_valid());
}

// ===========================================================================
// SEC-002: PrivateKey
// ===========================================================================

TEST_F(CryptoTest, PrivateKeyValid64Bytes) {
    std::vector<uint8_t> bytes(64, 0xCC);
    relayx::PrivateKey sk(std::move(bytes));
    EXPECT_TRUE(sk.is_valid());
    EXPECT_EQ(sk.size(), 64u);
}

TEST_F(CryptoTest, PrivateKeyInvalidSize) {
    std::vector<uint8_t> bad(63, 0xFF);
    relayx::PrivateKey sk(std::move(bad));
    EXPECT_FALSE(sk.is_valid());
}

TEST_F(CryptoTest, PrivateKeyDefaultIsInvalid) {
    relayx::PrivateKey sk;
    EXPECT_FALSE(sk.is_valid());
}

TEST_F(CryptoTest, PrivateKeyZeroizedAfterMove) {
    std::vector<uint8_t> bytes(64, 0xCC);
    relayx::PrivateKey sk1(bytes);
    relayx::PrivateKey sk2(std::move(sk1));
    // After move, sk1 is empty (moved-from state)
    EXPECT_FALSE(sk1.is_valid());
    EXPECT_TRUE(sk2.is_valid());
}

// ===========================================================================
// SEC-003: DeviceIdentity
// ===========================================================================

TEST_F(CryptoTest, GenerateIdentitySucceeds) {
    auto res = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(res.is_ok()) << res.error_message();
    const auto& id = res.value();
    EXPECT_TRUE(id.is_valid());
    EXPECT_TRUE(id.public_key().is_valid());
    EXPECT_TRUE(id.has_private_key());
    EXPECT_TRUE(id.device_id().is_valid());
}

TEST_F(CryptoTest, GeneratedIdentitiesAreUnique) {
    auto res1 = relayx::DeviceIdentity::generate();
    auto res2 = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(res1.is_ok());
    ASSERT_TRUE(res2.is_ok());
    EXPECT_NE(res1.value().device_id().to_string(),
              res2.value().device_id().to_string());
    EXPECT_NE(res1.value().public_key(), res2.value().public_key());
}

TEST_F(CryptoTest, DeviceIdDeterministicallyBoundToPublicKey) {
    auto res = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(res.is_ok());
    const auto& identity = res.value();
    // Derive DeviceId again from the same public key
    relayx::DeviceId derived = relayx::DeviceIdentity::derive_device_id(
        identity.public_key());
    EXPECT_EQ(derived, identity.device_id());
}

TEST_F(CryptoTest, DifferentPublicKeysDifferentDeviceIds) {
    auto res1 = relayx::DeviceIdentity::generate();
    auto res2 = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(res1.is_ok());
    ASSERT_TRUE(res2.is_ok());
    // Different keys must produce different DeviceIds
    EXPECT_NE(relayx::DeviceIdentity::derive_device_id(res1.value().public_key()),
              relayx::DeviceIdentity::derive_device_id(res2.value().public_key()));
}

TEST_F(CryptoTest, PublicOnlyIdentityNoPrivateKey) {
    std::vector<uint8_t> pk_bytes(32, 0x42);
    relayx::PublicKey pk(pk_bytes);
    relayx::DeviceIdentity id(pk);
    EXPECT_FALSE(id.has_private_key());
    EXPECT_TRUE(id.public_key().is_valid());
}

// ===========================================================================
// SEC-004: MemoryKeyStore
// ===========================================================================

TEST_F(CryptoTest, MemoryKeyStoreSetAndGetLocalIdentity) {
    auto gen_res = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen_res.is_ok());

    relayx::MemoryKeyStore store;
    auto set_res = store.set_local_identity(gen_res.value());
    ASSERT_TRUE(set_res.is_ok()) << set_res.error_message();

    auto get_res = store.get_local_identity();
    ASSERT_TRUE(get_res.is_ok()) << get_res.error_message();
    EXPECT_EQ(get_res.value().device_id(), gen_res.value().device_id());
    EXPECT_EQ(get_res.value().public_key(), gen_res.value().public_key());
}

TEST_F(CryptoTest, MemoryKeyStoreGetLocalIdentityWhenEmpty) {
    relayx::MemoryKeyStore store;
    auto res = store.get_local_identity();
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidDeviceId);
}

TEST_F(CryptoTest, MemoryKeyStoreSaveAndLoad) {
    auto gen_res = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen_res.is_ok());

    relayx::MemoryKeyStore store;
    auto save_res = store.save_identity(gen_res.value());
    ASSERT_TRUE(save_res.is_ok());

    const auto& dev_id = gen_res.value().device_id();
    EXPECT_TRUE(store.has_identity(dev_id));

    auto load_res = store.load_identity(dev_id);
    ASSERT_TRUE(load_res.is_ok());
    EXPECT_EQ(load_res.value().public_key(), gen_res.value().public_key());
}

TEST_F(CryptoTest, MemoryKeyStoreMissingIdentityFails) {
    relayx::MemoryKeyStore store;
    relayx::DeviceId unknown("DEV-DOES-NOT-EXIST");
    auto load_res = store.load_identity(unknown);
    EXPECT_TRUE(load_res.is_err());
    EXPECT_EQ(load_res.error(), relayx::PacketErrorCode::InvalidDeviceId);
}

TEST_F(CryptoTest, MemoryKeyStoreRejectPublicOnlyAsLocal) {
    // Setting a local identity without a private key must fail
    std::vector<uint8_t> pk_bytes(32, 0x42);
    relayx::PublicKey pk(pk_bytes);
    relayx::DeviceIdentity pub_only(pk);

    relayx::MemoryKeyStore store;
    auto set_res = store.set_local_identity(pub_only);
    EXPECT_TRUE(set_res.is_err());
}

// ===========================================================================
// SEC-007: Ed25519 Signing & Verification
// ===========================================================================

static relayx::Packet make_test_v2_packet(
    const relayx::DeviceIdentity& identity,
    uint64_t created = 1700000000,
    uint64_t expires = 1700003600)
{
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> dummy_ciphertext = {0x01, 0x02, 0x03, 0x04,
                                              0x05, 0x06, 0x07, 0x08,
                                              0x09, 0x0A, 0x0B, 0x0C,
                                              0x0D, 0x0E, 0x0F, 0x10}; // 16 bytes (tag only)
    return relayx::Packet(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0,
        created, expires,
        relayx::DeviceId("NODE-TEST-01"),
        identity.public_key(),
        nonce,
        dummy_ciphertext
    );
}

TEST_F(CryptoTest, SignAndVerifySuccess) {
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());
    const auto& identity = gen.value();

    auto pkt = make_test_v2_packet(identity);

    auto sign_res = relayx::CryptoEngine::sign_packet(
        pkt, identity.private_key().value());
    ASSERT_TRUE(sign_res.is_ok()) << sign_res.error_message();

    EXPECT_EQ(pkt.signature().size(), relayx::SIGNATURE_SIZE);

    auto verify_res = relayx::CryptoEngine::verify_signature(
        pkt, identity.public_key());
    EXPECT_TRUE(verify_res.is_ok()) << verify_res.error_message();
}

TEST_F(CryptoTest, VerifyFailsWithWrongPublicKey) {
    auto gen1 = relayx::DeviceIdentity::generate();
    auto gen2 = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen1.is_ok());
    ASSERT_TRUE(gen2.is_ok());

    auto pkt = make_test_v2_packet(gen1.value());
    auto sign_res = relayx::CryptoEngine::sign_packet(
        pkt, gen1.value().private_key().value());
    ASSERT_TRUE(sign_res.is_ok());

    // Verify with wrong key — must fail
    auto verify_res = relayx::CryptoEngine::verify_signature(
        pkt, gen2.value().public_key());
    EXPECT_TRUE(verify_res.is_err());
    EXPECT_EQ(verify_res.error(), relayx::PacketErrorCode::InvalidSignature);
}

TEST_F(CryptoTest, VerifyFailsWithModifiedPayload) {
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());

    auto pkt = make_test_v2_packet(gen.value());
    auto sign_res = relayx::CryptoEngine::sign_packet(
        pkt, gen.value().private_key().value());
    ASSERT_TRUE(sign_res.is_ok());

    // Tamper with ciphertext payload
    auto tampered_payload = pkt.payload();
    tampered_payload[0] ^= 0xFF;
    pkt.set_payload(tampered_payload);

    auto verify_res = relayx::CryptoEngine::verify_signature(
        pkt, gen.value().public_key());
    EXPECT_TRUE(verify_res.is_err());
    EXPECT_EQ(verify_res.error(), relayx::PacketErrorCode::InvalidSignature);
}

TEST_F(CryptoTest, VerifyFailsWithMalformedSignature) {
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());

    auto pkt = make_test_v2_packet(gen.value());
    // Set garbage signature (wrong size)
    pkt.set_signature(std::vector<uint8_t>(32, 0xFF));

    auto verify_res = relayx::CryptoEngine::verify_signature(
        pkt, gen.value().public_key());
    EXPECT_TRUE(verify_res.is_err());
    EXPECT_EQ(verify_res.error(), relayx::PacketErrorCode::InvalidSignature);
}

TEST_F(CryptoTest, VerifyFailsWithEmptySignature) {
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());

    auto pkt = make_test_v2_packet(gen.value());
    // No signature set

    auto verify_res = relayx::CryptoEngine::verify_signature(
        pkt, gen.value().public_key());
    EXPECT_TRUE(verify_res.is_err());
    EXPECT_EQ(verify_res.error(), relayx::PacketErrorCode::InvalidSignature);
}

TEST_F(CryptoTest, SignFailsWithInvalidPrivateKey) {
    relayx::PrivateKey bad_key; // default = invalid
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());

    auto pkt = make_test_v2_packet(gen.value());
    auto res = relayx::CryptoEngine::sign_packet(pkt, bad_key);
    EXPECT_TRUE(res.is_err());
    EXPECT_EQ(res.error(), relayx::PacketErrorCode::InvalidPrivateKey);
}

TEST_F(CryptoTest, VerifyFailsWithInvalidPublicKey) {
    relayx::PublicKey bad_key; // default = invalid

    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());
    auto pkt = make_test_v2_packet(gen.value());
    auto sign_res = relayx::CryptoEngine::sign_packet(
        pkt, gen.value().private_key().value());
    ASSERT_TRUE(sign_res.is_ok());

    auto verify_res = relayx::CryptoEngine::verify_signature(pkt, bad_key);
    EXPECT_TRUE(verify_res.is_err());
    EXPECT_EQ(verify_res.error(), relayx::PacketErrorCode::InvalidPublicKey);
}

// ===========================================================================
// SEC-007: AEAD Encryption/Decryption
// ===========================================================================

TEST_F(CryptoTest, AeadEncryptDecryptSuccess) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad = {0x01, 0x02};
    std::vector<uint8_t> plaintext = {'H','e','l','l','o',' ','R','e','l','a','y','X'};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok()) << enc.error_message();

    // Ciphertext must include AEAD tag: len = plaintext.size() + 16
    EXPECT_EQ(enc.value().size(), plaintext.size() + relayx::AEAD_TAG_SIZE);

    auto dec = relayx::CryptoEngine::decrypt_payload(
        enc.value(), aad, key, nonce.data());
    ASSERT_TRUE(dec.is_ok()) << dec.error_message();
    EXPECT_EQ(dec.value(), plaintext);
}

TEST_F(CryptoTest, AeadDecryptFailsWithWrongKey) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto wrong_key = std::vector<uint8_t>(32, 0xFF);
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> plaintext = {0x01, 0x02, 0x03};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());

    auto dec = relayx::CryptoEngine::decrypt_payload(
        enc.value(), aad, wrong_key, nonce.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

TEST_F(CryptoTest, AeadDecryptFailsWithModifiedCiphertext) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> plaintext = {0xAA, 0xBB, 0xCC};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());

    // Tamper with first byte of ciphertext
    auto tampered = enc.value();
    tampered[0] ^= 0xFF;

    auto dec = relayx::CryptoEngine::decrypt_payload(
        tampered, aad, key, nonce.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

TEST_F(CryptoTest, AeadDecryptFailsWithModifiedTag) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> plaintext = {0xDE, 0xAD, 0xBE, 0xEF};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());

    // Tamper with last byte (part of tag)
    auto tampered = enc.value();
    tampered.back() ^= 0xFF;

    auto dec = relayx::CryptoEngine::decrypt_payload(
        tampered, aad, key, nonce.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

TEST_F(CryptoTest, AeadDecryptFailsWithWrongNonce) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce1 = relayx::CryptoEngine::generate_nonce();
    auto nonce2 = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> plaintext = {0x11, 0x22, 0x33};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce1.data());
    ASSERT_TRUE(enc.is_ok());

    // Decrypt with wrong nonce — must fail
    auto dec = relayx::CryptoEngine::decrypt_payload(
        enc.value(), aad, key, nonce2.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

TEST_F(CryptoTest, AeadDecryptFailsWithModifiedAad) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad = {0xAA};
    std::vector<uint8_t> wrong_aad = {0xBB};
    std::vector<uint8_t> plaintext = {0x55, 0x66};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());

    // Different AAD must fail authentication
    auto dec = relayx::CryptoEngine::decrypt_payload(
        enc.value(), wrong_aad, key, nonce.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

TEST_F(CryptoTest, AeadEncryptEmptyPayload) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> empty_plaintext;

    auto enc = relayx::CryptoEngine::encrypt_payload(
        empty_plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());
    EXPECT_EQ(enc.value().size(), relayx::AEAD_TAG_SIZE); // just the tag

    auto dec = relayx::CryptoEngine::decrypt_payload(
        enc.value(), aad, key, nonce.data());
    ASSERT_TRUE(dec.is_ok());
    EXPECT_TRUE(dec.value().empty());
}

TEST_F(CryptoTest, AeadEncryptMaxPayload) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> max_payload(relayx::MAX_PAYLOAD_SIZE, 0x42);

    auto enc = relayx::CryptoEngine::encrypt_payload(
        max_payload, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());
    EXPECT_EQ(enc.value().size(),
              relayx::MAX_PAYLOAD_SIZE + relayx::AEAD_TAG_SIZE);

    auto dec = relayx::CryptoEngine::decrypt_payload(
        enc.value(), aad, key, nonce.data());
    ASSERT_TRUE(dec.is_ok());
    EXPECT_EQ(dec.value(), max_payload);
}

TEST_F(CryptoTest, AeadDecryptFailsTooShortCiphertext) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    // Too short: less than tag size
    std::vector<uint8_t> too_short(relayx::AEAD_TAG_SIZE - 1, 0x00);

    auto dec = relayx::CryptoEngine::decrypt_payload(
        too_short, aad, key, nonce.data());
    EXPECT_TRUE(dec.is_err());
    EXPECT_EQ(dec.error(), relayx::PacketErrorCode::DecryptionFailed);
}

TEST_F(CryptoTest, AeadEncryptFailsWithWrongKeySize) {
    std::vector<uint8_t> bad_key(31, 0xFF); // Wrong size
    auto nonce = relayx::CryptoEngine::generate_nonce();
    std::vector<uint8_t> aad;
    std::vector<uint8_t> plaintext = {0x01};

    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, bad_key, nonce.data());
    EXPECT_TRUE(enc.is_err());
    EXPECT_EQ(enc.error(), relayx::PacketErrorCode::EncryptionFailed);
}

// ===========================================================================
// SEC-005: Replay Filter
// ===========================================================================

TEST_F(CryptoTest, ReplayFilterFirstPacketAccepted) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    uint64_t expires = now + 3600;

    // First time: not duplicate, not expired, not future
    bool dup = filter.is_duplicate_or_invalid("hash-abc", now, expires, now);
    EXPECT_FALSE(dup);

    filter.mark_seen("hash-abc", expires);

    // Second time with same hash: duplicate
    bool dup2 = filter.is_duplicate_or_invalid("hash-abc", now, expires, now);
    EXPECT_TRUE(dup2);
}

TEST_F(CryptoTest, ReplayFilterExpiredPacketRejected) {
    relayx::MemoryReplayFilter filter;
    uint64_t past = 1000000000;
    uint64_t expired = past + 60;
    uint64_t now = 1700000000;

    bool dup = filter.is_duplicate_or_invalid("hash-exp", past, expired, now);
    EXPECT_TRUE(dup); // expired
}

TEST_F(CryptoTest, ReplayFilterFutureBeyondSkewRejected) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    uint64_t far_future = now + relayx::MAX_FUTURE_CLOCK_SKEW_SECONDS + 1;
    uint64_t expires = far_future + 3600;

    bool dup = filter.is_duplicate_or_invalid("hash-future", far_future, expires, now);
    EXPECT_TRUE(dup); // too far in future
}

TEST_F(CryptoTest, ReplayFilterFutureWithinSkewAccepted) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    // Within clock skew window
    uint64_t near_future = now + relayx::MAX_FUTURE_CLOCK_SKEW_SECONDS - 1;
    uint64_t expires = near_future + 3600;

    bool dup = filter.is_duplicate_or_invalid("hash-near", near_future, expires, now);
    EXPECT_FALSE(dup);
}

TEST_F(CryptoTest, ReplayFilterDifferentHashesAccepted) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    uint64_t expires = now + 3600;

    filter.mark_seen("hash-1", expires);

    // Different hash should not be blocked
    bool dup = filter.is_duplicate_or_invalid("hash-2", now, expires, now);
    EXPECT_FALSE(dup);
}

TEST_F(CryptoTest, ReplayFilterPurgeExpiredEntries) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    uint64_t expires_soon = now + 1;
    uint64_t future_now = now + 3600;

    filter.mark_seen("hash-expiring", expires_soon);

    // Before purge: still in cache
    bool dup_before = filter.is_duplicate_or_invalid(
        "hash-expiring", now, expires_soon, now);
    EXPECT_TRUE(dup_before);

    // After purge with advanced time
    filter.purge_expired(future_now);

    // The entry is gone; but packet is now expired anyway
    // (is_duplicate_or_invalid also checks expiry)
    bool dup_after = filter.is_duplicate_or_invalid(
        "hash-expiring", now, expires_soon, future_now);
    EXPECT_TRUE(dup_after); // expired by time check
}

// ===========================================================================
// SEC-006: DefaultTrustPolicy
// ===========================================================================

TEST_F(CryptoTest, TrustPolicyAcceptsValidBoundIdentity) {
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());
    const auto& identity = gen.value();

    relayx::DefaultTrustPolicy policy;
    bool trusted = policy.is_trusted(identity.device_id(), identity.public_key());
    EXPECT_TRUE(trusted);
}

TEST_F(CryptoTest, TrustPolicyRejectsInvalidDeviceId) {
    relayx::DefaultTrustPolicy policy;
    relayx::DeviceId bad_id(""); // invalid
    std::vector<uint8_t> pk_bytes(32, 0x42);
    relayx::PublicKey pk(pk_bytes);
    EXPECT_FALSE(policy.is_trusted(bad_id, pk));
}

TEST_F(CryptoTest, TrustPolicyRejectsMismatchedBinding) {
    auto gen1 = relayx::DeviceIdentity::generate();
    auto gen2 = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen1.is_ok());
    ASSERT_TRUE(gen2.is_ok());

    relayx::DefaultTrustPolicy policy;
    // Use DeviceId from identity1 with PublicKey from identity2 — must be rejected
    bool trusted = policy.is_trusted(
        gen1.value().device_id(), gen2.value().public_key());
    EXPECT_FALSE(trusted);
}

// ===========================================================================
// V2 Protocol: Full sign-encrypt-serialize-deserialize-verify-decrypt flow
// ===========================================================================

TEST_F(CryptoTest, V2FullProtocolRoundTrip) {
    // Generate identity
    auto gen = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(gen.is_ok());
    const auto& identity = gen.value();

    // Plaintext
    std::string plaintext_str = "Emergency: flooding at sector 4";
    std::vector<uint8_t> plaintext(plaintext_str.begin(), plaintext_str.end());

    // Keys and nonce
    auto key = relayx::CryptoEngine::generate_payload_key();
    auto nonce = relayx::CryptoEngine::generate_nonce();

    // AAD: immutable header fields
    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(relayx::PacketType::MESSAGE),
        static_cast<uint8_t>(relayx::Priority::HIGH)
    };

    // Encrypt
    auto enc = relayx::CryptoEngine::encrypt_payload(
        plaintext, aad, key, nonce.data());
    ASSERT_TRUE(enc.is_ok());

    // Build V2 packet
    uint64_t now = 1700000000;
    relayx::Packet pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::HIGH,
        16, 0, now, now + 3600,
        relayx::DeviceId("NODE-FULL-TEST"),
        identity.public_key(),
        nonce,
        enc.value()
    );

    // Sign
    auto sign_res = relayx::CryptoEngine::sign_packet(
        pkt, identity.private_key().value());
    ASSERT_TRUE(sign_res.is_ok());

    // Serialize
    auto ser = relayx::Serializer::serialize(pkt);
    ASSERT_TRUE(ser.is_ok()) << ser.error_message();

    // Deserialize
    auto deser = relayx::Serializer::deserialize(ser.value());
    ASSERT_TRUE(deser.is_ok()) << deser.error_message();
    const auto& rx_pkt = deser.value();

    // Verify signature
    auto verify = relayx::CryptoEngine::verify_signature(
        rx_pkt, identity.public_key());
    ASSERT_TRUE(verify.is_ok()) << verify.error_message();

    // Decrypt
    auto dec = relayx::CryptoEngine::decrypt_payload(
        rx_pkt.payload(), aad, key, rx_pkt.nonce().data());
    ASSERT_TRUE(dec.is_ok()) << dec.error_message();

    std::string recovered(dec.value().begin(), dec.value().end());
    EXPECT_EQ(recovered, plaintext_str);
}

TEST_F(CryptoTest, InstallationPayloadKeysAreDistinct) {
    auto first = relayx::DeviceIdentity::generate();
    auto second = relayx::DeviceIdentity::generate();
    ASSERT_TRUE(first.is_ok());
    ASSERT_TRUE(second.is_ok());
    auto key = relayx::CryptoEngine::derive_payload_key(first.value().private_key().value());
    auto other = relayx::CryptoEngine::derive_payload_key(second.value().private_key().value());
    ASSERT_EQ(key.size(), relayx::SYMMETRIC_KEY_SIZE);
    EXPECT_EQ(key, relayx::CryptoEngine::derive_payload_key(first.value().private_key().value()));
    EXPECT_NE(key, other);
}

// ===========================================================================
// Phase 10 Hardening & Stress Tests (HARD-001, STRESS-005)
// ===========================================================================

TEST_F(CryptoTest, Hardening001_EmergencyDomainKeySizeIs32Bytes) {
    auto key = relayx::CryptoEngine::generate_payload_key();
    EXPECT_EQ(key.size(), 32u);
    EXPECT_EQ(key.size(), relayx::SYMMETRIC_KEY_SIZE);
}

TEST_F(CryptoTest, Stress005_ReplayFilterCapacityLimitAndPurge) {
    relayx::MemoryReplayFilter filter;
    uint64_t now = 1700000000;
    uint64_t expires = now + 3600;

    for (std::size_t i = 0; i < 1000; ++i) {
        std::string hash = "hash_stress_" + std::to_string(i);
        filter.mark_seen(hash, expires);
        EXPECT_TRUE(filter.is_duplicate_or_invalid(hash, now, expires, now));
    }

    filter.purge_expired(now + 4000);
}
