#include "relayx/common/Types.hpp"

namespace relayx {

std::string to_string(MessageType type) {
    switch (type) {
        case MessageType::SOS: return "SOS";
        case MessageType::MEDICAL: return "MEDICAL";
        case MessageType::FIRE: return "FIRE";
        case MessageType::TRAPPED: return "TRAPPED";
        case MessageType::RESOURCE: return "RESOURCE";
        case MessageType::STATUS: return "STATUS";
        default: return "UNKNOWN";
    }
}

MessageType message_type_from_string(const std::string& str) {
    if (str == "SOS") return MessageType::SOS;
    if (str == "MEDICAL") return MessageType::MEDICAL;
    if (str == "FIRE") return MessageType::FIRE;
    if (str == "TRAPPED") return MessageType::TRAPPED;
    if (str == "RESOURCE") return MessageType::RESOURCE;
    if (str == "STATUS") return MessageType::STATUS;
    return MessageType::UNKNOWN;
}

std::string to_string(Priority priority) {
    switch (priority) {
        case Priority::CRITICAL: return "CRITICAL";
        case Priority::HIGH: return "HIGH";
        case Priority::NORMAL: return "NORMAL";
        case Priority::LOW: return "LOW";
        default: return "UNKNOWN";
    }
}

Priority priority_from_string(const std::string& str) {
    if (str == "CRITICAL") return Priority::CRITICAL;
    if (str == "HIGH") return Priority::HIGH;
    if (str == "NORMAL") return Priority::NORMAL;
    if (str == "LOW") return Priority::LOW;
    return Priority::UNKNOWN;
}

std::string to_string(PacketType type) {
    switch (type) {
        case PacketType::MESSAGE: return "MESSAGE";
        case PacketType::ACK: return "ACK";
        case PacketType::PEER_HELLO: return "PEER_HELLO";
        case PacketType::PEER_CAPABILITY: return "PEER_CAPABILITY";
        case PacketType::SYNC_REQUEST: return "SYNC_REQUEST";
        case PacketType::SYNC_RESPONSE: return "SYNC_RESPONSE";
        case PacketType::SYNC_ACK: return "SYNC_ACK";
        default: return "UNKNOWN";
    }
}

PacketType packet_type_from_string(const std::string& str) {
    if (str == "MESSAGE") return PacketType::MESSAGE;
    if (str == "ACK") return PacketType::ACK;
    if (str == "PEER_HELLO") return PacketType::PEER_HELLO;
    if (str == "PEER_CAPABILITY") return PacketType::PEER_CAPABILITY;
    if (str == "SYNC_REQUEST") return PacketType::SYNC_REQUEST;
    if (str == "SYNC_RESPONSE") return PacketType::SYNC_RESPONSE;
    if (str == "SYNC_ACK") return PacketType::SYNC_ACK;
    return PacketType::UNKNOWN;
}

} // namespace relayx
