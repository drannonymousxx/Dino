#ifndef RELAYX_COMMON_PROTOCOL_VERSION_HPP
#define RELAYX_COMMON_PROTOCOL_VERSION_HPP

#include <cstdint>
#include <string>

namespace relayx {

// PROTO-001: Centralized protocol versioning
class ProtocolVersion {
public:
    static constexpr uint8_t CURRENT_VERSION = 2;
    static constexpr uint8_t MIN_SUPPORTED_VERSION = 1;
    static constexpr uint8_t MAX_SUPPORTED_VERSION = 2;

    constexpr ProtocolVersion() : version_(CURRENT_VERSION) {}
    constexpr explicit ProtocolVersion(uint8_t version) : version_(version) {}

    [[nodiscard]] constexpr uint8_t value() const noexcept { return version_; }
    [[nodiscard]] bool is_supported() const noexcept {
        return version_ >= MIN_SUPPORTED_VERSION && version_ <= MAX_SUPPORTED_VERSION;
    }

    std::string to_string() const { return std::to_string(version_); }

    constexpr bool operator==(const ProtocolVersion& other) const noexcept { return version_ == other.version_; }
    constexpr bool operator!=(const ProtocolVersion& other) const noexcept { return version_ != other.version_; }
    constexpr bool operator<(const ProtocolVersion& other) const noexcept { return version_ < other.version_; }

private:
    uint8_t version_;
};

} // namespace relayx

#endif // RELAYX_COMMON_PROTOCOL_VERSION_HPP
