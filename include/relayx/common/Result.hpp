#ifndef RELAYX_COMMON_RESULT_HPP
#define RELAYX_COMMON_RESULT_HPP

#include <string>
#include <variant>
#include <utility>
#include <cstdint>

namespace relayx {

enum class PacketErrorCode : uint8_t {
    OK = 0,
    InvalidMessageId,
    InvalidDeviceId,
    UnsupportedVersion,
    InvalidPacketType,
    InvalidMessageType,
    InvalidPriority,
    InvalidTtl,
    InvalidHopCount,
    InvalidTimestamp,
    MalformedHeader,
    MalformedPacket,
    PayloadTooLarge,
    PacketTooLarge,
    TruncatedData,
    TrailingGarbage,
    InvalidPublicKey,
    InvalidPrivateKey,
    InvalidSignature,
    DecryptionFailed,
    EncryptionFailed,
    ReplayDetected,
    UntrustedDevice,
    ExpiredPacket
};

std::string to_string(PacketErrorCode code);

template <typename T, typename E = PacketErrorCode>
class Result {
public:
    Result(const T& value) : data_(value) {}
    Result(T&& value) : data_(std::move(value)) {}
    Result(E error, std::string message = "") 
        : data_(ErrorDetail{error, std::move(message)}) {}

    [[nodiscard]] bool is_ok() const noexcept {
        return std::holds_alternative<T>(data_);
    }

    [[nodiscard]] bool is_err() const noexcept {
        return std::holds_alternative<ErrorDetail>(data_);
    }

    [[nodiscard]] const T& value() const {
        return std::get<T>(data_);
    }

    [[nodiscard]] T& value() {
        return std::get<T>(data_);
    }

    [[nodiscard]] E error() const {
        if (is_err()) {
            return std::get<ErrorDetail>(data_).code;
        }
        return E{};
    }

    [[nodiscard]] const std::string& error_message() const {
        static const std::string empty;
        if (is_err()) {
            return std::get<ErrorDetail>(data_).message;
        }
        return empty;
    }

private:
    struct ErrorDetail {
        E code;
        std::string message;
    };

    std::variant<T, ErrorDetail> data_;
};

// Specialization for Result<void, E>
template <typename E>
class Result<void, E> {
public:
    Result(bool ok = true) : data_(ok ? std::variant<std::monostate, ErrorDetail>(std::monostate{}) : std::variant<std::monostate, ErrorDetail>(ErrorDetail{E{}, ""})) {}
    Result(E error, std::string message = "")
        : data_(ErrorDetail{error, std::move(message)}) {}

    [[nodiscard]] bool is_ok() const noexcept {
        return std::holds_alternative<std::monostate>(data_);
    }

    [[nodiscard]] bool is_err() const noexcept {
        return std::holds_alternative<ErrorDetail>(data_);
    }

    void value() const {}

    [[nodiscard]] E error() const {
        if (is_err()) {
            return std::get<ErrorDetail>(data_).code;
        }
        return E{};
    }

    [[nodiscard]] const std::string& error_message() const {
        static const std::string empty;
        if (is_err()) {
            return std::get<ErrorDetail>(data_).message;
        }
        return empty;
    }

private:
    struct ErrorDetail {
        E code;
        std::string message;
    };

    std::variant<std::monostate, ErrorDetail> data_;
};

} // namespace relayx

#endif // RELAYX_COMMON_RESULT_HPP
