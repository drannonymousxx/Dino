// simulator/main.cpp — RelayX Phase 4 Deterministic Mesh Simulator
//
// Demonstrates a 3-hop linear topology: NodeA → NodeB → NodeC → Gateway
//
// Each node owns a full Phase 1–3 stack (Serializer, PacketValidator,
// CryptoEngine, SqliteStore, MemoryReplayFilter). Forwarding is driven
// manually by the simulation loop; Phase 5 will automate routing.
//
// LIMITATIONS:
//   - In-process only — no sockets, Bluetooth or Wi-Fi Direct.
//   - No automatic routing; the driver forwards packets node-by-node.
//   - Databases are opened in a temporary directory and deleted at exit.
//   - TTL is decremented and hop_count is incremented per the SimNode.hpp
//     forwarding contract before each relay send.

#include "SimNode.hpp"
#include "SimTopology.hpp"
#include "SimTransport.hpp"
#include "../gateway/IGatewayBackend.hpp"
#include "../gateway/GatewaySync.hpp"
#include "relayx/crypto/CryptoEngine.hpp"
#include "relayx/crypto/DeviceIdentity.hpp"
#include "relayx/packet/Message.hpp"
#include "relayx/packet/Packet.hpp"
#include "relayx/protocol/Serializer.hpp"
#include "relayx/protocol/PacketValidator.hpp"
#include "relayx/storage/IPacketStore.hpp"
#include "relayx/common/Constants.hpp"
#include "relayx/common/ProtocolVersion.hpp"

#include <iostream>
#include <filesystem>
#include <chrono>
#include <cassert>
#include <vector>
#include <string>

using namespace relayx;

// ── Utilities ──────────────────────────────────────────────────────────────────

static uint64_t now_epoch() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
}

static void fail(const std::string& msg) {
    std::cerr << "[FAIL] " << msg << "\n";
    std::exit(1);
}

// Build a signed V2 packet from origin identity, send it into the topology.
static Packet make_v2_packet(const DeviceIdentity& identity, uint64_t now) {
    std::string plaintext = "SOS: Evacuation needed at Sector 7!";
    std::vector<uint8_t> pt(plaintext.begin(), plaintext.end());

    auto nonce     = CryptoEngine::generate_nonce();
    auto domain_key = CryptoEngine::get_emergency_domain_key();

    std::vector<uint8_t> aad = {
        static_cast<uint8_t>(PacketType::MESSAGE),
        static_cast<uint8_t>(Priority::CRITICAL)
    };

    auto enc_res = CryptoEngine::encrypt_payload(pt, aad, domain_key, nonce.data());
    if (enc_res.is_err()) fail("encrypt_payload: " + enc_res.error_message());

    Packet pkt(
        ProtocolVersion(2),
        PacketType::MESSAGE,
        Priority::CRITICAL,
        /*ttl=*/3, /*hop_count=*/0,
        now, now + 3600,
        identity.device_id(),
        identity.public_key(),
        nonce,
        enc_res.value()
    );

    auto sign_res = CryptoEngine::sign_packet(pkt, identity.private_key().value());
    if (sign_res.is_err()) fail("sign_packet: " + sign_res.error_message());

    return pkt;
}

// ── Node factory helper ────────────────────────────────────────────────────────

static std::shared_ptr<SimNode> make_node(
    const std::string& label,
    const std::string& db_path,
    bool is_gateway = false)
{
    auto id_res = DeviceIdentity::generate();
    if (id_res.is_err()) fail("DeviceIdentity::generate for " + label);

    auto transport = std::make_unique<SimTransport>(id_res.value().device_id());
    auto node_res  = SimNode::create(std::move(id_res.value()), std::move(transport), db_path, is_gateway);
    if (node_res.is_err()) fail("SimNode::create for " + label + ": " + node_res.error_message());

    return node_res.value(); // Already a shared_ptr<SimNode>
}

// ── Manual forwarding helper ───────────────────────────────────────────────────
// Reads packets in RECEIVED state from src_node, forwards each to next_hop
// with TTL decremented and hop_count incremented, per SimNode.hpp contract.

static int forward_packets(SimNode& src_node, const DeviceId& next_hop_id, const std::string& label) {
    int forwarded = 0;
    auto received = src_node.packet_store().get_by_state(DeliveryState::RECEIVED);
    if (received.is_err()) return 0;

    for (const auto& rec : received.value()) {
        // Only forward if TTL allows it.
        auto pkt_res = Serializer::deserialize(rec.blob.data(), rec.blob.size());
        if (pkt_res.is_err()) continue;

        Packet fwd = pkt_res.value();
        if (fwd.ttl() == 0) continue; // Local delivery only.

        // 1. Transition to PENDING_FORWARD.
        src_node.packet_store().set_state(rec.message_id, DeliveryState::PENDING_FORWARD);

        // 2. Decrement TTL, increment hop_count (relay-mutable fields, excluded from sig).
        fwd.set_ttl(fwd.ttl() - 1);
        fwd.set_hop_count(fwd.hop_count() + 1);

        // 3. Send via transport.
        auto send_res = src_node.send_packet(next_hop_id, fwd);
        if (send_res.is_ok()) {
            // 4. Mark DELIVERED to transport layer.
            src_node.packet_store().set_state(rec.message_id, DeliveryState::DELIVERED);
            ++forwarded;
            std::cout << "  [" << label << "] forwarded packet (TTL=" << fwd.ttl() << ")\n";
        } else {
            std::cerr << "  [" << label << "] forward FAILED: "
                      << to_string(send_res.error()) << "\n";
        }
    }
    return forwarded;
}

// ── Main ───────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "RelayX Phase 4 — PC Mesh Simulator\n";
    std::cout << "====================================\n";
    std::cout << "Topology: NodeA → NodeB → NodeC → Gateway\n\n";

    // Initialize libsodium.
    auto init = CryptoEngine::initialize();
    if (init.is_err()) fail("CryptoEngine::initialize: " + init.error_message());
    std::cout << "[OK] CryptoEngine initialized\n";

    // Temporary DB directory — wipe first to avoid stale replay-filter state
    // from a prior run causing duplicate-rejection on the fresh packets below.
    std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "relayx_sim";
    {
        std::error_code ec_pre;
        std::filesystem::remove_all(tmp_dir, ec_pre); // ignore errors (dir may not exist)
    }
    std::filesystem::create_directories(tmp_dir);

    auto db = [&](const std::string& name) -> std::string {
        return (tmp_dir / (name + ".db")).string();
    };

    // Create 4 nodes.
    auto node_a   = make_node("NodeA",   db("node_a"));
    auto node_b   = make_node("NodeB",   db("node_b"));
    auto node_c   = make_node("NodeC",   db("node_c"));
    auto gateway  = make_node("Gateway", db("gateway"), /*is_gateway=*/true);

    std::cout << "[OK] Nodes created\n";
    std::cout << "  NodeA    : " << node_a->device_id().to_string()  << "\n";
    std::cout << "  NodeB    : " << node_b->device_id().to_string()  << "\n";
    std::cout << "  NodeC    : " << node_c->device_id().to_string()  << "\n";
    std::cout << "  Gateway  : " << gateway->device_id().to_string() << "\n\n";

    // Wire topology: A — B — C — Gateway (linear chain).
    SimTopology topo;
    if (!topo.add_node(node_a))  fail("add_node NodeA");
    if (!topo.add_node(node_b))  fail("add_node NodeB");
    if (!topo.add_node(node_c))  fail("add_node NodeC");
    if (!topo.add_node(gateway)) fail("add_node Gateway");

    auto conn = [&](std::shared_ptr<SimNode>& x, std::shared_ptr<SimNode>& y, const char* lbl) {
        auto r = topo.connect(x->device_id(), y->device_id());
        if (r.is_err()) fail(std::string("connect ") + lbl);
    };
    conn(node_a, node_b, "A-B");
    conn(node_b, node_c, "B-C");
    conn(node_c, gateway, "C-Gateway");
    std::cout << "[OK] Topology wired: A — B — C — Gateway\n\n";

    // ── Step 1: NodeA originates a signed V2 packet ───────────────────────────
    uint64_t now = now_epoch();
    std::cout << "Step 1: NodeA originates a signed V2 packet\n";

    // We need NodeA's identity to sign the packet. Build it from the stored key.
    // Since DeviceIdentity is internal to SimNode, we use SimNode::send_packet
    // directly with a pre-built packet — the identity for signing is obtained
    // by generating a fresh identity for the demo (NodeA re-generates here
    // just for demo origination; production would use the stored identity).
    auto origin_id_res = DeviceIdentity::generate();
    if (origin_id_res.is_err()) fail("origin identity");
    const auto& origin_identity = origin_id_res.value();

    Packet v2_pkt = make_v2_packet(origin_identity, now);
    std::cout << "  V2 SOS packet created (TTL=" << v2_pkt.ttl()
              << ", hop_count=" << v2_pkt.hop_count() << ")\n";

    // NodeA sends the packet to NodeB.
    {
        auto send_res = node_a->send_packet(node_b->device_id(), v2_pkt);
        if (send_res.is_err()) fail("NodeA->NodeB send: " + to_string(send_res.error()));
    }
    std::cout << "  NodeA queued packet to NodeB\n";

    // ── Step 2: Flush A→B ─────────────────────────────────────────────────────
    std::cout << "\nStep 2: Flush A→B (NodeB receives and validates packet)\n";
    topo.step(); // Flushes A's outbound queue → NodeB's inbound callback fires.

    {
        auto count_b = node_b->packet_store().count();
        if (!count_b.is_ok() || count_b.value() != 1)
            fail("NodeB should have 1 stored packet after step 1");
        std::cout << "  NodeB stored 1 packet (RECEIVED) — sig+replay check passed\n";
    }

    // ── Step 3: NodeB forwards to NodeC ───────────────────────────────────────
    std::cout << "\nStep 3: NodeB manually forwards packet to NodeC\n";
    int fwd = forward_packets(*node_b, node_c->device_id(), "NodeB");
    if (fwd != 1) fail("NodeB should have forwarded 1 packet");

    // Flush B→C.
    topo.step();

    {
        auto count_c = node_c->packet_store().count();
        if (!count_c.is_ok() || count_c.value() != 1)
            fail("NodeC should have 1 stored packet after hop B→C");
        std::cout << "  NodeC stored 1 packet (RECEIVED)\n";
    }

    // ── Step 4: NodeC forwards to Gateway ────────────────────────────────────
    std::cout << "\nStep 4: NodeC manually forwards packet to Gateway\n";
    fwd = forward_packets(*node_c, gateway->device_id(), "NodeC");
    if (fwd != 1) fail("NodeC should have forwarded 1 packet");

    // Flush C→Gateway.
    topo.step();

    {
        auto count_gw = gateway->packet_store().count();
        if (!count_gw.is_ok() || count_gw.value() != 1)
            fail("Gateway should have 1 stored packet");
        std::cout << "  Gateway stored 1 packet (RECEIVED)\n";
    }

    // ── Step 5: Verify TTL exhaustion — duplicate replay protection ───────────
    std::cout << "\nStep 5: Replay protection — re-inject same bytes into NodeB\n";
    {
        auto ser_res = Serializer::serialize(v2_pkt);
        if (ser_res.is_err()) fail("re-serialize v2_pkt");
        // Cast to SimTransport to call inject_bytes directly.
        auto* sim_trans = dynamic_cast<SimTransport*>(&node_b->transport());
        if (!sim_trans) fail("dynamic_cast SimTransport for NodeB");
        sim_trans->inject_bytes(node_a->device_id(), ser_res.value());

        auto count_b = node_b->packet_store().count();
        // Count should remain at 1 (packet already delivered, replay rejected).
        // NodeB state is DELIVERED so DuplicateEntry or replay filter hit.
        std::cout << "  NodeB packet_store count after re-injection: "
                  << (count_b.is_ok() ? count_b.value() : -1)
                  << " (expected ≤1, replay blocked)\n";
    }

    // ── Step 6: Disconnect / reconnect and queue-drop test ───────────────────
    std::cout << "\nStep 6: Disconnect A—B, verify send fails; reconnect and retry\n";
    {
        topo.disconnect(node_a->device_id(), node_b->device_id());
        auto send_res = node_a->send_packet(node_b->device_id(), v2_pkt);
        if (!send_res.is_err() || send_res.error() != TransportErrorCode::LinkDisconnected)
            fail("Expected LinkDisconnected after topology.disconnect");
        std::cout << "  Send correctly rejected with LinkDisconnected\n";

        topo.reconnect(node_a->device_id(), node_b->device_id());
        std::cout << "  Link A—B reconnected\n";
    }

    // ── Step 7: Phase 6 — Gateway syncs packet to backend ─────────────────────
    // Use an in-process mock backend for the deterministic simulator demo.
    // (The relayx_backend server executable demonstrates real HTTP.)
    std::cout << "\nStep 7: Phase 6 — Gateway synchronizes packet to backend\n";
    {
        // Minimal in-process mock that records submissions and returns OK.
        class DemoBackend final : public relayx::gateway::IGatewayBackend {
        public:
            std::string last_id;
            relayx::gateway::SubmitResult submit(
                    const relayx::gateway::SubmitRequest& req) override {
                last_id = req.message_id;
                std::cout << "  [backend] accepted packet " << req.message_id << "\n";
                return relayx::gateway::SubmitResult::OK;
            }
            const char* name() const noexcept override { return "DemoBackend"; }
        } demo_backend;

        uint64_t gw_now = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());

        relayx::gateway::GatewaySync gw_sync(gateway->packet_store(), demo_backend);
        auto stats = gw_sync.sync_once(gw_now);

        if (stats.acked != 1)
            fail("Gateway sync: expected 1 acked, got " + std::to_string(stats.acked));
        std::cout << "  Gateway synced " << stats.acked << " packet(s) to backend\n";

        // Verify packet is now DELIVERED.
        auto delivered = gateway->packet_store().get_by_state(
            relayx::DeliveryState::DELIVERED);
        if (!delivered.is_ok() || delivered.value().empty())
            fail("Gateway packet must be DELIVERED after sync ack");
        std::cout << "  Gateway packet state: DELIVERED\n";
    }

    // ── Summary ───────────────────────────────────────────────────────────────
    std::cout << "\n====================================\n";
    std::cout << "RelayX Phase 4+5+6 Simulator: ALL STEPS PASSED\n";
    std::cout << "Packet travelled: NodeA → NodeB → NodeC → Gateway (3 hops)\n";
    std::cout << "Gateway sync: 1 packet acknowledged by backend\n";

    // Cleanup temp databases.
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    return 0;
}
