// BleTransport.cpp — Phase 9 Real Device BLE/L2CAP Byte Transport implementation.

#include "relayx/transport/BleTransport.hpp"
#include "relayx/common/Constants.hpp"

namespace relayx {
namespace transport {

void BleTransport::set_receive_callback(ReceiveCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    receive_callback_ = std::move(callback);
}

void BleTransport::register_peer(const DeviceId& peer_id, bool connected) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto& link = peers_[peer_id.to_string()];
    link.connected = connected;
}

void BleTransport::unregister_peer(const DeviceId& peer_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    peers_.erase(peer_id.to_string());
}

void BleTransport::set_connected(const DeviceId& peer_id, bool connected) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = peers_.find(peer_id.to_string());
    if (it != peers_.end()) {
        it->second.connected = connected;
    }
}

bool BleTransport::is_connected(const DeviceId& peer_id) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = peers_.find(peer_id.to_string());
    return (it != peers_.end()) && it->second.connected;
}

Result<void, TransportErrorCode>
BleTransport::send(const DeviceId& peer_id, const std::vector<uint8_t>& bytes) {
    if (bytes.size() > MAX_PACKET_SIZE) {
        return Result<void, TransportErrorCode>(TransportErrorCode::PayloadTooLarge, "Frame exceeds MAX_PACKET_SIZE");
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = peers_.find(peer_id.to_string());
    if (it == peers_.end()) {
        return Result<void, TransportErrorCode>(TransportErrorCode::PeerNotFound, "Peer link not registered");
    }

    if (!it->second.connected) {
        return Result<void, TransportErrorCode>(TransportErrorCode::LinkDisconnected, "Peer is disconnected");
    }

    // Check queue capacity (measured in framed items)
    if (it->second.frame_count >= MAX_OUTBOUND_QUEUE) {
        return Result<void, TransportErrorCode>(TransportErrorCode::QueueFull, "Outbound queue full");
    }

    // 4-byte big-endian framing header
    uint32_t len = static_cast<uint32_t>(bytes.size());
    it->second.outbound_queue.push_back(static_cast<uint8_t>((len >> 24) & 0xFF));
    it->second.outbound_queue.push_back(static_cast<uint8_t>((len >> 16) & 0xFF));
    it->second.outbound_queue.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
    it->second.outbound_queue.push_back(static_cast<uint8_t>(len & 0xFF));

    // Append frame bytes
    for (uint8_t b : bytes) {
        it->second.outbound_queue.push_back(b);
    }
    it->second.frame_count++;

    return Result<void, TransportErrorCode>();
}

std::vector<uint8_t> BleTransport::get_pending_outbound(const DeviceId& peer_id, std::size_t max_bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = peers_.find(peer_id.to_string());
    if (it == peers_.end() || it->second.outbound_queue.empty()) {
        if (it != peers_.end()) {
            it->second.frame_count = 0;
        }
        return {};
    }

    std::size_t count = std::min(max_bytes, it->second.outbound_queue.size());
    std::vector<uint8_t> chunk;
    chunk.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        chunk.push_back(it->second.outbound_queue.front());
        it->second.outbound_queue.pop_front();
    }

    if (it->second.outbound_queue.empty()) {
        it->second.frame_count = 0;
    }

    return chunk;
}

void BleTransport::clear_outbound(const DeviceId& peer_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = peers_.find(peer_id.to_string());
    if (it != peers_.end()) {
        it->second.outbound_queue.clear();
        it->second.frame_count = 0;
    }
}

Result<void, TransportErrorCode>
BleTransport::receive_chunk(const DeviceId& peer_id, const std::vector<uint8_t>& chunk) {
    ReceiveCallback cb;
    std::vector<std::vector<uint8_t>> completed_frames;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = peers_.find(peer_id.to_string());
        if (it == peers_.end()) {
            return Result<void, TransportErrorCode>(TransportErrorCode::PeerNotFound, "Peer not registered");
        }

        if (!it->second.connected) {
            return Result<void, TransportErrorCode>(TransportErrorCode::LinkDisconnected, "Peer disconnected");
        }

        auto& buf = it->second.inbound_buffer;

        // Allocation safety: prevent memory exhaustion from untrusted stream chunks
        constexpr std::size_t MAX_CHUNK_STREAM = 65536; // 64 KB safety bound
        if (chunk.size() > MAX_CHUNK_STREAM || buf.size() + chunk.size() > MAX_CHUNK_STREAM) {
            buf.clear();
            return Result<void, TransportErrorCode>(TransportErrorCode::PayloadTooLarge, "Chunk stream exceeds maximum buffer limit");
        }

        buf.insert(buf.end(), chunk.begin(), chunk.end());

        // Parse length-prefixed frames
        while (buf.size() >= 4) {
            uint32_t frame_len = (static_cast<uint32_t>(buf[0]) << 24) |
                                 (static_cast<uint32_t>(buf[1]) << 16) |
                                 (static_cast<uint32_t>(buf[2]) << 8)  |
                                  static_cast<uint32_t>(buf[3]);

            if (frame_len > MAX_PACKET_SIZE) {
                buf.clear(); // Purge corrupted stream
                return Result<void, TransportErrorCode>(TransportErrorCode::PayloadTooLarge, "Framed payload exceeds max size");
            }

            if (buf.size() < 4 + frame_len) {
                break; // Need more bytes
            }

            std::vector<uint8_t> frame(buf.begin() + 4, buf.begin() + 4 + frame_len);
            completed_frames.push_back(std::move(frame));

            buf.erase(buf.begin(), buf.begin() + 4 + frame_len);
        }

        cb = receive_callback_;
    }

    if (cb) {
        for (const auto& frame : completed_frames) {
            cb(peer_id, frame);
        }
    }

    return Result<void, TransportErrorCode>();
}

} // namespace transport
} // namespace relayx
