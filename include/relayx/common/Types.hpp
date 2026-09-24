#ifndef RELAYX_COMMON_TYPES_HPP
#define RELAYX_COMMON_TYPES_HPP

#include <string>
#include <cstdint>

namespace relayx {

// PROTO-004: Logical emergency message types
enum class MessageType : uint8_t {
    UNKNOWN = 0,
    SOS = 1,
    MEDICAL = 2,
    FIRE = 3,
    TRAPPED = 4,
    RESOURCE = 5,
    STATUS = 6
};

// PROTO-005: Message priority levels
enum class Priority : uint8_t {
    UNKNOWN = 0,
    CRITICAL = 1,
    HIGH = 2,
    NORMAL = 3,
    LOW = 4
};

// PROTO-003: Network packet types
enum class PacketType : uint8_t {
    UNKNOWN = 0,
    MESSAGE = 1,
    ACK = 2,
    PEER_HELLO = 3,
    PEER_CAPABILITY = 4,
    SYNC_REQUEST = 5,
    SYNC_RESPONSE = 6,
    SYNC_ACK = 7
};

// String conversion helpers
std::string to_string(MessageType type);
MessageType message_type_from_string(const std::string& str);

std::string to_string(Priority priority);
Priority priority_from_string(const std::string& str);

std::string to_string(PacketType type);
PacketType packet_type_from_string(const std::string& str);

} // namespace relayx

#endif // RELAYX_COMMON_TYPES_HPP
