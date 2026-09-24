#ifndef RELAYX_PACKET_MESSAGE_HPP
#define RELAYX_PACKET_MESSAGE_HPP

#include "relayx/common/Types.hpp"
#include "relayx/common/MessageId.hpp"
#include "relayx/common/DeviceId.hpp"
#include "relayx/common/Result.hpp"

#include <vector>
#include <string>
#include <cstdint>

namespace relayx {

// Logical emergency message model
class Message {
public:
    Message() = default;
    Message(MessageId message_id,
            DeviceId origin_device_id,
            MessageType message_type,
            Priority priority,
            uint64_t created_at,
            uint64_t expires_at,
            std::vector<uint8_t> payload);

    // Factory helper to construct a new emergency message
    static Result<Message> create(DeviceId origin_device_id,
                                  MessageType message_type,
                                  Priority priority,
                                  uint64_t created_at,
                                  uint64_t expires_at,
                                  std::vector<uint8_t> payload);

    static Result<Message> create(DeviceId origin_device_id,
                                  MessageType message_type,
                                  Priority priority,
                                  uint64_t created_at,
                                  uint64_t expires_at,
                                  const std::string& text_payload);

    [[nodiscard]] const MessageId& message_id() const noexcept { return message_id_; }
    [[nodiscard]] const DeviceId& origin_device_id() const noexcept { return origin_device_id_; }
    [[nodiscard]] MessageType message_type() const noexcept { return message_type_; }
    [[nodiscard]] Priority priority() const noexcept { return priority_; }
    [[nodiscard]] uint64_t created_at() const noexcept { return created_at_; }
    [[nodiscard]] uint64_t expires_at() const noexcept { return expires_at_; }
    [[nodiscard]] const std::vector<uint8_t>& payload() const noexcept { return payload_; }

    [[nodiscard]] Result<void> validate() const;

    // Binary payload conversion routines for embedding inside Packet envelope
    [[nodiscard]] std::vector<uint8_t> serialize() const;
    static Result<Message> deserialize(const std::vector<uint8_t>& bytes);
    static Result<Message> deserialize(const uint8_t* data, std::size_t size);

private:
    MessageId message_id_;
    DeviceId origin_device_id_;
    MessageType message_type_{MessageType::UNKNOWN};
    Priority priority_{Priority::UNKNOWN};
    uint64_t created_at_{0};
    uint64_t expires_at_{0};
    std::vector<uint8_t> payload_;
};

} // namespace relayx

#endif // RELAYX_PACKET_MESSAGE_HPP
