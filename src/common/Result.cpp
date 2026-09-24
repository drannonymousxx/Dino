#include "relayx/common/Result.hpp"

namespace relayx {

std::string to_string(PacketErrorCode code) {
    switch (code) {
        case PacketErrorCode::OK: return "OK";
        case PacketErrorCode::InvalidMessageId: return "InvalidMessageId";
        case PacketErrorCode::InvalidDeviceId: return "InvalidDeviceId";
        case PacketErrorCode::UnsupportedVersion: return "UnsupportedVersion";
        case PacketErrorCode::InvalidPacketType: return "InvalidPacketType";
        case PacketErrorCode::InvalidMessageType: return "InvalidMessageType";
        case PacketErrorCode::InvalidPriority: return "InvalidPriority";
        case PacketErrorCode::InvalidTtl: return "InvalidTtl";
        case PacketErrorCode::InvalidHopCount: return "InvalidHopCount";
        case PacketErrorCode::InvalidTimestamp: return "InvalidTimestamp";
        case PacketErrorCode::MalformedHeader: return "MalformedHeader";
        case PacketErrorCode::MalformedPacket: return "MalformedPacket";
        case PacketErrorCode::PayloadTooLarge: return "PayloadTooLarge";
        case PacketErrorCode::PacketTooLarge: return "PacketTooLarge";
        case PacketErrorCode::TruncatedData: return "TruncatedData";
        case PacketErrorCode::TrailingGarbage: return "TrailingGarbage";
        case PacketErrorCode::InvalidPublicKey: return "InvalidPublicKey";
        case PacketErrorCode::InvalidPrivateKey: return "InvalidPrivateKey";
        case PacketErrorCode::InvalidSignature: return "InvalidSignature";
        case PacketErrorCode::DecryptionFailed: return "DecryptionFailed";
        case PacketErrorCode::EncryptionFailed: return "EncryptionFailed";
        case PacketErrorCode::ReplayDetected: return "ReplayDetected";
        case PacketErrorCode::UntrustedDevice: return "UntrustedDevice";
        case PacketErrorCode::ExpiredPacket: return "ExpiredPacket";
        default: return "UnknownError";
    }
}

} // namespace relayx
