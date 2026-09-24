#include "relayx/packet/Message.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/common/ProtocolVersion.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/crypto/IKeyStore.hpp"
#include "relayx/storage/SqliteStore.hpp"
#include <iostream>
#include <chrono>
#include <filesystem>


int main() {
    std::cout << "RelayX Node — Protocol Version "
              << static_cast<int>(relayx::ProtocolVersion::CURRENT_VERSION) << "\n";
    std::cout << "===================================\n";

    // Initialize libsodium
    auto init_result = relayx::CryptoEngine::initialize();
    if (init_result.is_err()) {
        std::cerr << "FATAL: CryptoEngine init failed: "
                  << init_result.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] CryptoEngine initialized\n";

    // --- Phase 1 Smoke Test ---
    uint64_t now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );

    auto msg_res = relayx::Message::create(
        relayx::DeviceId("NODE-ALPHA-01"),
        relayx::MessageType::SOS,
        relayx::Priority::CRITICAL,
        now,
        now + 3600,
        "Emergency: Evacuation needed at Sector 7!"
    );
    if (msg_res.is_err()) {
        std::cerr << "Phase 1 FAIL: message create: " << msg_res.error_message() << "\n";
        return 1;
    }

    auto pkt_res = relayx::Packet::from_message(msg_res.value(), 16, 0);
    if (pkt_res.is_err()) {
        std::cerr << "Phase 1 FAIL: packet create: " << pkt_res.error_message() << "\n";
        return 1;
    }

    auto ser_res = relayx::Serializer::serialize(pkt_res.value());
    if (ser_res.is_err()) {
        std::cerr << "Phase 1 FAIL: serialize: " << ser_res.error_message() << "\n";
        return 1;
    }

    auto deser_res = relayx::Serializer::deserialize(ser_res.value());
    if (deser_res.is_err()) {
        std::cerr << "Phase 1 FAIL: deserialize: " << deser_res.error_message() << "\n";
        return 1;
    }

    std::cout << "[OK] Phase 1: V1 packet round-trip ("
              << ser_res.value().size() << " bytes)\n";

    // --- Phase 2 Smoke Test ---
    auto identity_res = relayx::DeviceIdentity::generate();
    if (identity_res.is_err()) {
        std::cerr << "Phase 2 FAIL: key generation: " << identity_res.error_message() << "\n";
        return 1;
    }
    const auto& identity = identity_res.value();
    std::cout << "[OK] Phase 2: DeviceIdentity generated: "
              << identity.device_id().to_string() << "\n";

    // Store identity
    relayx::MemoryKeyStore key_store;
    auto store_res = key_store.set_local_identity(identity);
    if (store_res.is_err()) {
        std::cerr << "Phase 2 FAIL: key store: " << store_res.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: MemoryKeyStore configured\n";

    // Encrypt a payload
    std::string plaintext = "Encrypted emergency payload";
    std::vector<uint8_t> plaintext_bytes(plaintext.begin(), plaintext.end());
    auto nonce = relayx::CryptoEngine::generate_nonce();
    auto domain_key = relayx::CryptoEngine::get_emergency_domain_key();

    // Build AAD from immutable header fields
    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(relayx::PacketType::MESSAGE),
        static_cast<uint8_t>(relayx::Priority::CRITICAL)
    };

    auto enc_res = relayx::CryptoEngine::encrypt_payload(
        plaintext_bytes, aad, domain_key, nonce.data());
    if (enc_res.is_err()) {
        std::cerr << "Phase 2 FAIL: encrypt: " << enc_res.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: Payload encrypted ("
              << enc_res.value().size() << " bytes ciphertext)\n";

    // Build V2 packet
    relayx::Packet v2_pkt(
        relayx::ProtocolVersion(2),
        relayx::PacketType::MESSAGE,
        relayx::Priority::CRITICAL,
        16, 0, now, now + 3600,
        relayx::DeviceId("NODE-ALPHA-01"),
        identity.public_key(),
        nonce,
        enc_res.value()
    );

    // Sign
    if (!identity.has_private_key()) {
        std::cerr << "Phase 2 FAIL: no private key for signing\n";
        return 1;
    }
    auto sign_res = relayx::CryptoEngine::sign_packet(
        v2_pkt, identity.private_key().value());
    if (sign_res.is_err()) {
        std::cerr << "Phase 2 FAIL: sign: " << sign_res.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: Ed25519 signature applied\n";

    // Verify
    auto verify_res = relayx::CryptoEngine::verify_signature(
        v2_pkt, identity.public_key());
    if (verify_res.is_err()) {
        std::cerr << "Phase 2 FAIL: verify: " << verify_res.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: Ed25519 signature verified\n";

    // Serialize V2
    auto v2_ser = relayx::Serializer::serialize(v2_pkt);
    if (v2_ser.is_err()) {
        std::cerr << "Phase 2 FAIL: V2 serialize: " << v2_ser.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: V2 packet serialized ("
              << v2_ser.value().size() << " bytes)\n";

    // Deserialize V2
    auto v2_deser = relayx::Serializer::deserialize(v2_ser.value());
    if (v2_deser.is_err()) {
        std::cerr << "Phase 2 FAIL: V2 deserialize: " << v2_deser.error_message() << "\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: V2 packet deserialized\n";

    // Decrypt
    const auto& v2_deser_pkt = v2_deser.value();
    auto dec_res = relayx::CryptoEngine::decrypt_payload(
        v2_deser_pkt.payload(), aad, domain_key,
        v2_deser_pkt.nonce().data());
    if (dec_res.is_err()) {
        std::cerr << "Phase 2 FAIL: decrypt: " << dec_res.error_message() << "\n";
        return 1;
    }
    std::string recovered(dec_res.value().begin(), dec_res.value().end());
    if (recovered != plaintext) {
        std::cerr << "Phase 2 FAIL: plaintext mismatch\n";
        return 1;
    }
    std::cout << "[OK] Phase 2: Payload decrypted and verified\n";

    // --- Phase 3 Smoke Test ---
    std::string test_db_file = "relayx_test.db";
    std::error_code ec;
    std::filesystem::remove(test_db_file, ec);
    std::filesystem::remove(test_db_file + "-wal", ec);
    std::filesystem::remove(test_db_file + "-shm", ec);

    {
        auto db_open_res = relayx::SqliteStore::open(test_db_file);
        if (db_open_res.is_err()) {
            std::cerr << "Phase 3 FAIL: SqliteStore open: " << db_open_res.error_message() << std::endl;
            return 1;
        }
        auto store = std::move(db_open_res.value());
        std::cout << "[OK] Phase 3: SqliteStore initialized (" << test_db_file << ")" << std::endl;

        std::string msg_id = "018f4a72-6a5b-7c3d-8e9f-0123456789ab";
        auto insert_res = store.insert(msg_id, v2_pkt, v2_ser.value(), now);
        if (insert_res.is_err()) {
            std::cerr << "Phase 3 FAIL: packet insert: " << insert_res.error_message() << std::endl;
            return 1;
        }
        std::cout << "[OK] Phase 3: V2 packet persisted to SQLite" << std::endl;

        auto record_res = store.get(msg_id);
        if (record_res.is_err()) {
            std::cerr << "Phase 3 FAIL: packet get: " << record_res.error_message() << std::endl;
            return 1;
        }
        std::cout << "[OK] Phase 3: Packet record retrieved from SQLite" << std::endl;

        auto state_res = store.set_state(msg_id, relayx::DeliveryState::PENDING_FORWARD);
        if (state_res.is_err()) {
            std::cerr << "Phase 3 FAIL: state transition: " << state_res.error_message() << std::endl;
            return 1;
        }
        std::cout << "[OK] Phase 3: Packet state updated to PENDING_FORWARD" << std::endl;

        std::string test_hash = "abc123def4567890abc123def4567890abc123def4567890abc123def4567890";
        auto replay_res = store.mark_seen(test_hash, now + 3600);
        if (replay_res.is_err()) {
            std::cerr << "Phase 3 FAIL: replay mark_seen: " << replay_res.error_message() << std::endl;
            return 1;
        }
        std::cout << "[OK] Phase 3: Replay hash persisted" << std::endl;
    } // SqliteStore destructed and closed here before file cleanup

    std::filesystem::remove(test_db_file, ec);
    std::filesystem::remove(test_db_file + "-wal", ec);
    std::filesystem::remove(test_db_file + "-shm", ec);

    std::cout << "===================================" << std::endl;
    std::cout << "RelayX Phase 3 Verification: ALL TESTS PASSED" << std::endl;
    return 0;
}


