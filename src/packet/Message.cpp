#include "relayx/packet/Message.hpp"
#include "relayx/common/Constants.hpp"

namespace relayx {

Message::Message(MessageId message_id,
                 DeviceId origin_device_id,
                 MessageType message_type,
                 Priority priority,
                 uint64_t created_at,
                 uint64_t expires_at,
                 std::vector<uint8_t> payload)
    : message_id_(std::move(message_id)),
      origin_device_id_(std::move(origin_device_id)),
      message_type_(message_type),
      priority_(priority),
      created_at_(created_at),
      expires_at_(expires_at),
      payload_(std::move(payload)) {}

Result<Message> Message::create(DeviceId origin_device_id,
                                MessageType message_type,
                                Priority priority,
                                uint64_t created_at,
                                uint64_t expires_at,
                                std::vector<uint8_t> payload) {
    Message msg(MessageId::generate(),
                std::move(origin_device_id),
                message_type,
                priority,
                created_at,
                expires_at,
                std::move(payload));

    auto validation = msg.validate();
    if (validation.is_err()) {
        return Result<Message>(validation.error(), validation.error_message());
    }
    return Result<Message>(std::move(msg));
}

Result<Message> Message::create(DeviceId origin_device_id,
                                MessageType message_type,
                                Priority priority,
                                uint64_t created_at,
                                uint64_t expires_at,
                                const std::string& text_payload) {
    std::vector<uint8_t> payload_bytes(text_payload.begin(), text_payload.end());
    return create(std::move(origin_device_id),
                  message_type,
                  priority,
                  created_at,
                  expires_at,
                  std::move(payload_bytes));
}

Result<void> Message::validate() const {
    if (!message_id_.is_valid()) {
        return Result<void>(PacketErrorCode::InvalidMessageId, "Message ID is missing or malformed UUID");
    }

    if (!origin_device_id_.is_valid()) {
        return Result<void>(PacketErrorCode::InvalidDeviceId, "Origin Device ID is invalid or empty");
    }

    if (message_type_ == MessageType::UNKNOWN) {
        return Result<void>(PacketErrorCode::InvalidMessageType, "Message type cannot be UNKNOWN");
    }

    if (priority_ == Priority::UNKNOWN) {
        return Result<void>(PacketErrorCode::InvalidPriority, "Priority cannot be UNKNOWN");
    }

    if (expires_at_ < created_at_) {
        return Result<void>(PacketErrorCode::InvalidTimestamp, "expires_at must be >= created_at");
    }

    if (payload_.size() > MAX_PAYLOAD_SIZE) {
        return Result<void>(PacketErrorCode::PayloadTooLarge, "Payload exceeds maximum payload size limit (1024 bytes)");
    }

    return Result<void>(true);
}

std::vector<uint8_t> Message::serialize() const {
    std::vector<uint8_t> buf;
    
    // 1. Message ID length (uint16_t) + string bytes
    const std::string& msg_id_str = message_id_.to_string();
    uint16_t msg_id_len = static_cast<uint16_t>(msg_id_str.length());
    buf.push_back(static_cast<uint8_t>((msg_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(msg_id_len & 0xFF));
    buf.insert(buf.end(), msg_id_str.begin(), msg_id_str.end());

    // 2. Origin Device ID length (uint16_t) + string bytes
    const std::string& dev_id_str = origin_device_id_.to_string();
    uint16_t dev_id_len = static_cast<uint16_t>(dev_id_str.length());
    buf.push_back(static_cast<uint8_t>((dev_id_len >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(dev_id_len & 0xFF));
    buf.insert(buf.end(), dev_id_str.begin(), dev_id_str.end());

    // 3. Message Type (uint8_t)
    buf.push_back(static_cast<uint8_t>(message_type_));

    // 4. Priority (uint8_t)
    buf.push_back(static_cast<uint8_t>(priority_));

    // 5. Created At (uint64_t big-endian)
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((created_at_ >> (i * 8)) & 0xFF));
    }

    // 6. Expires At (uint64_t big-endian)
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((expires_at_ >> (i * 8)) & 0xFF));
    }

    // 7. Payload length (uint32_t big-endian) + raw payload bytes
    uint32_t payload_len = static_cast<uint32_t>(payload_.size());
    for (int i = 3; i >= 0; --i) {
        buf.push_back(static_cast<uint8_t>((payload_len >> (i * 8)) & 0xFF));
    }
    buf.insert(buf.end(), payload_.begin(), payload_.end());

    return buf;
}

Result<Message> Message::deserialize(const std::vector<uint8_t>& bytes) {
    return deserialize(bytes.data(), bytes.size());
}

Result<Message> Message::deserialize(const uint8_t* data, std::size_t size) {
    std::size_t offset = 0;

    // Minimum size: 2 (msg_id_len) + 2 (dev_id_len) + 1 (type) + 1 (priority) + 8 (created) + 8 (expires) + 4 (payload_len) = 26 bytes
    if (size < 26) {
        return Result<Message>(PacketErrorCode::TruncatedData, "Message buffer too short");
    }

    // 1. Message ID
    uint16_t msg_id_len = (static_cast<uint16_t>(data[offset]) << 8) | static_cast<uint16_t>(data[offset + 1]);
    offset += 2;
    if (offset + msg_id_len > size) {
        return Result<Message>(PacketErrorCode::TruncatedData, "Truncated message ID");
    }
    std::string msg_id_str(reinterpret_cast<const char*>(data + offset), msg_id_len);
    offset += msg_id_len;

    // 2. Device ID
    if (offset + 2 > size) {
        return Result<Message>(PacketErrorCode::TruncatedData, "Truncated device ID length");
    }
    uint16_t dev_id_len = (static_cast<uint16_t>(data[offset]) << 8) | static_cast<uint16_t>(data[offset + 1]);
    offset += 2;
    if (offset + dev_id_len > size) {
        return Result<Message>(PacketErrorCode::TruncatedData, "Truncated device ID");
    }
    std::string dev_id_str(reinterpret_cast<const char*>(data + offset), dev_id_len);
    offset += dev_id_len;

    // 3. Message Type & Priority & Timestamps
    if (offset + 1 + 1 + 8 + 8 + 4 > size) {
        return Result<Message>(PacketErrorCode::TruncatedData, "Truncated message header fields");
    }

    MessageType msg_type = static_cast<MessageType>(data[offset++]);
    Priority priority = static_cast<Priority>(data[offset++]);

    uint64_t created_at = 0;
    for (int i = 0; i < 8; ++i) {
        created_at = (created_at << 8) | static_cast<uint64_t>(data[offset++]);
    }

    uint64_t expires_at = 0;
    for (int i = 0; i < 8; ++i) {
        expires_at = (expires_at << 8) | static_cast<uint64_t>(data[offset++]);
    }

    uint32_t payload_len = 0;
    for (int i = 0; i < 4; ++i) {
        payload_len = (payload_len << 8) | static_cast<uint32_t>(data[offset++]);
    }

    if (payload_len > MAX_PAYLOAD_SIZE) {
        return Result<Message>(PacketErrorCode::PayloadTooLarge, "Message payload size exceeds limit");
    }

    if (offset + payload_len > size) {
        return Result<Message>(PacketErrorCode::TruncatedData, "Truncated message payload");
    }

    std::vector<uint8_t> payload(data + offset, data + offset + payload_len);
    offset += payload_len;

    if (offset != size) {
        return Result<Message>(PacketErrorCode::TrailingGarbage, "Trailing unparsed bytes in message buffer");
    }

    Message msg(MessageId(msg_id_str),
                DeviceId(dev_id_str),
                msg_type,
                priority,
                created_at,
                expires_at,
                std::move(payload));

    auto validation = msg.validate();
    if (validation.is_err()) {
        return Result<Message>(validation.error(), validation.error_message());
    }

    return Result<Message>(std::move(msg));
}

} // namespace relayx
